#!/usr/bin/env python3
"""Render PASS on an SSD1680 through host-created J-Link MCP transactions.

The temporary GIGA firmware is only a generic GPIO/SPI executor. This host
creates every SSD1680 command and pixel, then restores and verifies the full
original 2 MiB GIGA flash image before exiting.
"""

from __future__ import annotations

import argparse
import asyncio
import base64
import hashlib
import json
import re
import struct
import sys
import time
from pathlib import Path
from typing import Any

import httpx
from mcp import ClientSession
from mcp.client.streamable_http import streamable_http_client

PANEL_WIDTH = 128
PANEL_HEIGHT = 296
LANDSCAPE_WIDTH = 296
LANDSCAPE_HEIGHT = 128
FRAME_BYTES = PANEL_WIDTH * PANEL_HEIGHT // 8
SPI_CLOCK_HZ = 2_000_000
EXPECTED_CPUID = {"m7": "0x411fc271", "m4": "0x410fc241"}
EXPECTED_DPIDR = "0x6ba02477"
WIRING = {
    "VCC": "3.3V",
    "GND": "GND",
    "CLK": "D13 / SPI1 SCK",
    "DIN": "D11 / SPI1 MOSI",
    "CS": "D10",
    "DC": "D9",
    "RST": "D8",
    "BUSY": "D7",
    "MISO": "not connected (write-only display)",
}
REQUIRED_TOOLS = {
    "dependency_doctor",
    "get_capabilities",
    "hardware_preflight",
    "deploy_protocol_bridge",
    "get_protocol_bridge_status",
    "protocol_bridge_control",
    "protocol_bridge_exchange",
    "protocol_bridge_receive",
    "restore_flash_backup",
    "reset_target",
    "run_target",
    "prepare_giga_dual_core_debug",
    "verify_audit_chain",
}
GLYPHS = {
    "P": ("11110", "10001", "10001", "11110", "10000", "10000", "10000"),
    "A": ("01110", "10001", "10001", "11111", "10001", "10001", "10001"),
    "S": ("01111", "10000", "10000", "01110", "00001", "00001", "11110"),
}


class DemoError(RuntimeError):
    pass


def unpack(result: Any) -> Any:
    if result.isError:
        detail = " ".join(
            text for item in result.content if (text := getattr(item, "text", None))
        )
        raise DemoError(detail or "MCP tool call failed")
    if result.structuredContent is not None:
        value = result.structuredContent
        return value.get("result", value) if isinstance(value, dict) else value
    for item in result.content:
        if text := getattr(item, "text", None):
            return json.loads(text)
    raise DemoError("MCP result contained no JSON")


def choose_serial(requested: str | None, discovered: str | None, kind: str) -> str:
    serial = requested or discovered
    if not serial:
        raise DemoError(f"{kind} selection is ambiguous; pass --{kind}-serial")
    return serial


def verify_identity(result: dict[str, Any], core: str) -> None:
    if not result.get("ok"):
        raise DemoError(f"{core.upper()} identity operation failed")
    identity = result.get("target_identity", {})
    cpuid = str(identity.get("cpuid", "")).lower()
    dpidr = str(identity.get("dpidr", "")).lower()
    voltage = identity.get("target_voltage")
    if cpuid != EXPECTED_CPUID[core] or dpidr != EXPECTED_DPIDR:
        raise DemoError(
            f"unexpected {core.upper()} identity: CPUID={cpuid}, DPIDR={dpidr}"
        )
    if not isinstance(voltage, (int, float)) or voltage < 1.0:
        raise DemoError(f"unsafe {core.upper()} target voltage: {voltage!r}")


def register_values(preflight: dict[str, Any]) -> list[str]:
    try:
        memory = preflight["register_snapshot"]["parsed"]["memory"]
        return [str(value) for row in memory for value in row["values"]]
    except (KeyError, TypeError) as exc:
        raise DemoError("no boot/protection register snapshot") from exc


def load_full_lut(source: Path) -> bytes:
    text = source.read_text(encoding="utf-8")
    match = re.search(
        r"constexpr\s+uint8_t\s+kFullUpdateLut\[\]\s*=\s*\{(.*?)\};",
        text,
        flags=re.DOTALL,
    )
    if not match:
        raise DemoError(f"could not locate kFullUpdateLut in {source}")
    values = [
        int(token, 0)
        for token in re.findall(r"0[xX][0-9A-Fa-f]+|\b\d+\b", match.group(1))
    ]
    if len(values) != 159 or any(value > 0xFF for value in values):
        raise DemoError(f"full LUT must contain 159 bytes; found {len(values)}")
    return bytes(values)


def render_pass() -> bytes:
    """Render 292x126 PASS into the rotated SSD1680 memory layout."""
    frame = bytearray([0xFF] * FRAME_BYTES)
    scale_x, scale_y, gap = 14, 18, 4
    text_width = 4 * 5 * scale_x + 3 * gap
    text_height = 7 * scale_y
    origin_x = (LANDSCAPE_WIDTH - text_width) // 2
    origin_y = (LANDSCAPE_HEIGHT - text_height) // 2

    def black(logical_x: int, logical_y: int) -> None:
        physical_x = PANEL_WIDTH - 1 - logical_y
        physical_y = logical_x
        index = physical_y * (PANEL_WIDTH // 8) + physical_x // 8
        frame[index] &= ~(0x80 >> (physical_x & 7))

    cursor_x = origin_x
    for character in "PASS":
        for row, bits in enumerate(GLYPHS[character]):
            for column, bit in enumerate(bits):
                if bit == "0":
                    continue
                left = cursor_x + column * scale_x
                top = origin_y + row * scale_y
                for y in range(top, top + scale_y):
                    for x in range(left, left + scale_x):
                        black(x, y)
        cursor_x += 5 * scale_x + gap
    return bytes(frame)


class DisplayBridge:
    def __init__(self, client: ClientSession, selector: dict[str, Any]) -> None:
        self.client = client
        self.selector = selector
        self.dc_state: bool | None = None
        self.spi_transactions = 0
        self.spi_write_bytes = 0
        self.miso_bytes = 0
        self.host_hashes: list[str] = []
        self.miso_hashes: list[str] = []
        self.operation_ids: list[str] = []

    async def call(self, name: str, arguments: dict[str, Any]) -> Any:
        return unpack(await self.client.call_tool(name, arguments))

    def validate(
        self, result: dict[str, Any], protocol: str, operation: str, count: int
    ) -> bytes:
        if result.get("protocol") != protocol or result.get("operation") != operation:
            raise DemoError(f"unexpected bridge acknowledgement for {operation}")
        payload = base64.b64decode(result.get("data_base64", ""), validate=True)
        if result.get("byte_count") != count or len(payload) != count:
            raise DemoError(f"{operation} acknowledged the wrong byte count")
        if result.get("sha256") != hashlib.sha256(payload).hexdigest():
            raise DemoError(f"{operation} response SHA-256 mismatch")
        command = result.get("command", {})
        if not command.get("ok"):
            raise DemoError(f"{operation} transport command failed")
        if operation_id := command.get("operation_id"):
            self.operation_ids.append(operation_id)
        return payload

    async def configure_gpio(
        self,
        pin: str,
        mode: str,
        pull: str = "none",
        initial_value: bool | None = None,
    ) -> None:
        request: dict[str, Any] = {
            "operation": "gpio_configure",
            "pin": pin,
            "mode": mode,
            "pull": pull,
        }
        if initial_value is not None:
            request["initial_value"] = initial_value
        result = await self.call(
            "protocol_bridge_control", {"request": request, "selector": self.selector}
        )
        self.validate(result, "gpio", "gpio_configure", 0)

    async def write_gpio(self, pin: str, value: bool) -> None:
        result = await self.call(
            "protocol_bridge_exchange",
            {
                "request": {"operation": "gpio_write", "pin": pin, "value": value},
                "selector": self.selector,
            },
        )
        self.validate(result, "gpio", "gpio_write", 0)

    async def read_gpio(self, pin: str) -> int:
        result = await self.call(
            "protocol_bridge_exchange",
            {
                "request": {"operation": "gpio_read", "pin": pin},
                "selector": self.selector,
            },
        )
        payload = self.validate(result, "gpio", "gpio_read", 1)
        if payload[0] not in (0, 1):
            raise DemoError(f"invalid GPIO value for {pin}: {payload[0]}")
        return payload[0]

    async def set_dc(self, data_mode: bool) -> None:
        if self.dc_state != data_mode:
            await self.write_gpio("D9", data_mode)
            self.dc_state = data_mode

    async def spi(self, payload: bytes) -> None:
        result = await self.call(
            "protocol_bridge_exchange",
            {
                "request": {
                    "operation": "spi_exchange",
                    "bus": 1,
                    "chip_select": "D10",
                    "clock_hz": SPI_CLOCK_HZ,
                    "mode": 0,
                    "bit_order": "msb_first",
                    "fill_byte": 0xFF,
                    "read_length": 0,
                    "data_base64": base64.b64encode(payload).decode("ascii"),
                },
                "selector": self.selector,
            },
        )
        returned = self.validate(result, "spi", "spi_exchange", len(payload))
        metadata = result.get("metadata", {})
        expected = {"bus": 1, "chip_select": "D10", "clock_hz": SPI_CLOCK_HZ, "mode": 0}
        if any(metadata.get(key) != value for key, value in expected.items()):
            raise DemoError(f"SPI acknowledgement metadata mismatch: {metadata}")
        self.spi_transactions += 1
        self.spi_write_bytes += len(payload)
        self.miso_bytes += len(returned)
        self.host_hashes.append(hashlib.sha256(payload).hexdigest())
        self.miso_hashes.append(hashlib.sha256(returned).hexdigest())

    async def command(self, value: int) -> None:
        await self.set_dc(False)
        await self.spi(bytes([value]))

    async def data(self, values: bytes | list[int]) -> None:
        payload = bytes(values)
        await self.set_dc(True)
        await self.spi(payload)

    async def wait_level(self, level: int, timeout: float, label: str) -> None:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if await self.read_gpio("D7") == level:
                return
            await asyncio.sleep(0.02)
        raise DemoError(f"BUSY did not reach {level} while {label}")

    async def busy_cycle(self, idle: int, label: str) -> dict[str, int]:
        observed: list[dict[str, int]] = []
        asserted: dict[str, int] | None = None
        returned: dict[str, int] | None = None
        for _ in range(4):
            observed.extend(await self.receive_gpio_events(3000))
            for event in observed:
                if asserted is None and event["value"] != idle:
                    asserted = event
                elif asserted is not None and event["value"] == idle:
                    returned = event
                    break
            if returned is not None:
                break
        if asserted is None:
            raise DemoError(f"BUSY did not assert during {label}")
        if returned is None:
            raise DemoError(f"BUSY did not return idle during {label}")
        if await self.read_gpio("D7") != idle:
            raise DemoError(f"BUSY final level is not idle after {label}")
        duration_us = (returned["timestamp_us"] - asserted["timestamp_us"]) & (
            (1 << 64) - 1
        )
        return {
            "event_count": len(observed),
            "assert_timestamp_us": asserted["timestamp_us"],
            "active_duration_ms": round(duration_us / 1000),
        }

    async def watch_gpio(self, pin: str) -> None:
        result = await self.call(
            "protocol_bridge_control",
            {
                "request": {"operation": "gpio_watch", "pin": pin, "edge": "change"},
                "selector": self.selector,
            },
        )
        self.validate(result, "gpio", "gpio_watch", 0)

    async def receive_gpio_events(self, timeout_ms: int) -> list[dict[str, int]]:
        result = await self.call(
            "protocol_bridge_receive",
            {
                "request": {
                    "protocol": "gpio",
                    "channel": 7,
                    "limit": 4096,
                    "drain": True,
                    "timeout_ms": timeout_ms,
                },
                "selector": self.selector,
            },
        )
        count = result.get("byte_count")
        if not isinstance(count, int):
            raise DemoError("GPIO receive response has no byte count")
        payload = self.validate(result, "gpio", "gpio_receive", count)
        if result.get("overflow"):
            raise DemoError("GPIO BUSY event queue overflowed")
        events: list[dict[str, int]] = []
        offset = 0
        while offset < len(payload):
            if len(payload) - offset < 11:
                raise DemoError("truncated GPIO event header")
            channel, length, timestamp_us = struct.unpack_from("<BHQ", payload, offset)
            offset += 11
            end = offset + length
            if channel != 7 or length != 3 or end > len(payload):
                raise DemoError("invalid GPIO BUSY event record")
            pin, value = struct.unpack_from("<HB", payload, offset)
            if pin != 7 or value not in (0, 1):
                raise DemoError("invalid D7 BUSY event payload")
            events.append({"value": value, "timestamp_us": timestamp_us})
            offset = end
        return events

    async def memory_area(self) -> None:
        await self.command(0x44)
        await self.data([0x00, 0x0F])
        await self.command(0x45)
        await self.data([0x00, 0x00, 0x27, 0x01])

    async def memory_pointer(self) -> None:
        await self.command(0x4E)
        await self.data([0x00])
        await self.command(0x4F)
        await self.data([0x00, 0x00])

    async def full_lut(self, lut: bytes) -> None:
        await self.command(0x32)
        await self.data(lut[:153])
        await self.command(0x3F)
        await self.data(lut[153:154])
        await self.command(0x03)
        await self.data(lut[154:155])
        await self.command(0x04)
        await self.data(lut[155:158])
        await self.command(0x2C)
        await self.data(lut[158:159])

    async def initialize(self, lut: bytes) -> dict[str, int]:
        await self.configure_gpio("D8", "output", initial_value=True)
        await self.configure_gpio("D9", "output", initial_value=False)
        await self.configure_gpio("D7", "input", pull="up")
        await asyncio.sleep(0.005)
        pull_up = await self.read_gpio("D7")
        await self.configure_gpio("D7", "input", pull="down")
        await asyncio.sleep(0.005)
        pull_down = await self.read_gpio("D7")
        if pull_up != pull_down:
            raise DemoError("D7 BUSY follows internal pulls and appears disconnected")
        await self.configure_gpio("D7", "input")
        await asyncio.sleep(0.005)
        idle = await self.read_gpio("D7")
        await self.watch_gpio("D7")

        await self.write_gpio("D8", True)
        await asyncio.sleep(0.020)
        await self.write_gpio("D8", False)
        await asyncio.sleep(0.005)
        await self.write_gpio("D8", True)
        await asyncio.sleep(0.020)
        await self.wait_level(idle, 3.0, "waiting after hardware reset")
        await self.command(0x12)
        await self.wait_level(idle, 3.0, "waiting after software reset")
        await self.command(0x01)
        await self.data([0x27, 0x01, 0x00])
        await self.command(0x11)
        await self.data([0x03])
        await self.memory_area()
        await self.command(0x21)
        await self.data([0x00, 0x80])
        await self.memory_pointer()
        await self.full_lut(lut)
        return {"pull_up": pull_up, "pull_down": pull_down, "idle": idle}

    async def display(
        self, frame: bytes, lut: bytes, idle: int, label: str
    ) -> dict[str, int]:
        if len(frame) != FRAME_BYTES:
            raise DemoError("invalid framebuffer size")
        await self.full_lut(lut)
        await self.memory_area()
        await self.memory_pointer()
        await self.command(0x24)
        await self.data(frame)
        await self.memory_pointer()
        await self.command(0x26)
        await self.data(frame)
        await self.receive_gpio_events(0)
        await self.command(0x22)
        await self.data([0xC7])
        await self.command(0x20)
        return await self.busy_cycle(idle, label)

    def evidence(self) -> dict[str, Any]:
        return {
            "transactions": self.spi_transactions,
            "host_write_bytes": self.spi_write_bytes,
            "host_payload_chain_sha256": hashlib.sha256(
                "".join(self.host_hashes).encode("ascii")
            ).hexdigest(),
            "miso_bytes_clocked": self.miso_bytes,
            "miso_response_chain_sha256": hashlib.sha256(
                "".join(self.miso_hashes).encode("ascii")
            ).hexdigest(),
            "miso_interpretation": (
                "not SSD1680 readback: D12/MISO is unconnected; bytes verify only "
                "bridge response length and integrity"
            ),
            "bridge_operation_ids": self.operation_ids,
        }


async def run(args: argparse.Namespace) -> dict[str, Any]:
    if not args.execute:
        raise DemoError("this changes GIGA flash temporarily; rerun with --execute")
    if not 0 <= args.hold_seconds <= 300:
        raise DemoError("--hold-seconds must be between 0 and 300")
    token = args.token_file.read_text(encoding="utf-8").strip()
    if not token:
        raise DemoError(f"empty token file: {args.token_file}")
    lut = load_full_lut(args.driver_source)
    pass_frame = render_pass()
    white_frame = bytes([0xFF] * FRAME_BYTES)
    headers = {"Authorization": f"Bearer {token}"}
    async with httpx.AsyncClient(
        headers=headers, timeout=httpx.Timeout(args.timeout, connect=10.0)
    ) as http:
        health = await http.get(args.url.removesuffix("/mcp") + "/healthz")
        health.raise_for_status()
        async with (
            streamable_http_client(args.url, http_client=http) as streams,
            ClientSession(streams[0], streams[1]) as client,
        ):
            await client.initialize()
            tools = {tool.name for tool in (await client.list_tools()).tools}
            if missing := REQUIRED_TOOLS - tools:
                raise DemoError("missing MCP tools: " + ", ".join(sorted(missing)))
            doctor = unpack(await client.call_tool("dependency_doctor", {}))
            failed = [
                c["name"] for c in doctor["checks"] if c["required"] and not c["ok"]
            ]
            if failed:
                raise DemoError(
                    "required dependency checks failed: " + ", ".join(failed)
                )
            caps = unpack(await client.call_tool("get_capabilities", {}))
            probe = choose_serial(
                args.probe_serial, caps.get("selected_probe_serial"), "probe"
            )
            board = choose_serial(
                args.board_serial, caps.get("selected_board_serial"), "board"
            )
            selector = {
                "probe_serial": probe,
                "board_serial": board,
                "target_profile": "arduino_giga_r1",
                "core": "m7",
                "interface": "SWD",
                "speed_khz": 4000,
            }
            before = unpack(
                await client.call_tool(
                    "hardware_preflight",
                    {"selector": selector, "prepare_dual_core": True},
                )
            )
            if not before.get("ok"):
                raise DemoError("GIGA hardware preflight failed")
            verify_identity(before["m7_identity"], "m7")
            verify_identity(before["m4_identity"], "m4")
            original_registers = register_values(before)

            backup = restore = after = audit = deploy = None
            display_evidence = bridge_evidence = None
            active_error: BaseException | None = None
            try:
                deploy = unpack(
                    await client.call_tool(
                        "deploy_protocol_bridge", {"selector": selector}
                    )
                )
                backup = deploy.get("backup")
                if (
                    not backup
                    or backup.get("size") != 0x200000
                    or not re.fullmatch(r"[0-9a-f]{64}", backup.get("sha256", ""))
                ):
                    raise DemoError("no authorized 2 MiB original-flash backup")
                status = unpack(
                    await client.call_tool(
                        "get_protocol_bridge_status", {"selector": selector}
                    )
                )
                if not {"D7", "D8", "D9", "D10"} <= set(status.get("safe_pins", [])):
                    raise DemoError("bridge does not authorize D7-D10")
                display = DisplayBridge(client, selector)
                busy = await display.initialize(lut)
                clear_cycle = await display.display(
                    white_frame, lut, busy["idle"], "clear"
                )
                pass_cycle = await display.display(
                    pass_frame, lut, busy["idle"], "PASS"
                )
                if args.hold_seconds:
                    print(
                        f"PASS is displayed; holding {args.hold_seconds:g} seconds before restore",
                        file=sys.stderr,
                        flush=True,
                    )
                    await asyncio.sleep(args.hold_seconds)
                display_evidence = {
                    "busy_line_driven": True,
                    "busy_pull_up": busy["pull_up"],
                    "busy_pull_down": busy["pull_down"],
                    "busy_idle_level": busy["idle"],
                    "clear_busy_cycle": clear_cycle,
                    "pass_busy_cycle": pass_cycle,
                    "pass_frame_sha256": hashlib.sha256(pass_frame).hexdigest(),
                    "pass_bounds": "292x126 centered in 296x128 landscape",
                    "pre_restore_hold_seconds": args.hold_seconds,
                }
                bridge_evidence = display.evidence()
            except BaseException as exc:  # noqa: BLE001 - restore on cancellation
                active_error = exc
            finally:
                if backup is not None:
                    try:
                        restore = unpack(
                            await client.call_tool(
                                "restore_flash_backup",
                                {
                                    "backup_path": backup["path"],
                                    "address": 0x08000000,
                                    "expected_sha256": backup["sha256"],
                                    "selector": selector,
                                },
                            )
                        )
                        if not restore.get("ok"):
                            raise DemoError("full original-flash restore/verify failed")

                        m7_selector = dict(selector, core="m7")
                        m7_reset = unpack(
                            await client.call_tool(
                                "reset_target",
                                {"selector": m7_selector, "halt": False},
                            )
                        )
                        if not m7_reset.get("ok"):
                            raise DemoError("could not reset M7 to run")
                        after = unpack(
                            await client.call_tool(
                                "hardware_preflight",
                                {"selector": selector, "prepare_dual_core": True},
                            )
                        )
                        if not after.get("ok"):
                            raise DemoError("post-restore preflight failed")
                        verify_identity(after["m7_identity"], "m7")
                        verify_identity(after["m4_identity"], "m4")
                        if register_values(after) != original_registers:
                            raise DemoError("boot/protection registers changed")

                        # Reset restored M7 first, then let preflight transiently
                        # release M4 before addressing that core. Resetting M7
                        # after the release would reassert the original M4 hold.
                        m4_selector = dict(selector, core="m4")
                        final_release = unpack(
                            await client.call_tool(
                                "prepare_giga_dual_core_debug",
                                {"selector": selector},
                            )
                        )
                        if not final_release.get("ok"):
                            raise DemoError("could not release restored M4 to run")
                        for core_selector, core in (
                            (m4_selector, "M4"),
                            (m7_selector, "M7"),
                        ):
                            resumed = unpack(
                                await client.call_tool(
                                    "run_target", {"selector": core_selector}
                                )
                            )
                            if not resumed.get("ok"):
                                raise DemoError(f"could not run {core}")
                    except BaseException as restore_exc:  # noqa: BLE001
                        active_error = DemoError(
                            f"{active_error}; restoration also failed: {restore_exc}"
                            if active_error
                            else str(restore_exc)
                        )
                try:
                    audit = unpack(await client.call_tool("verify_audit_chain", {}))
                    if not audit.get("ok") and active_error is None:
                        active_error = DemoError("MCP audit chain verification failed")
                except BaseException as audit_exc:  # noqa: BLE001
                    if active_error is None:
                        active_error = audit_exc
            if active_error is not None:
                raise active_error
            if not all(
                (
                    deploy,
                    backup,
                    restore,
                    after,
                    audit,
                    display_evidence,
                    bridge_evidence,
                )
            ):
                raise DemoError("demonstration evidence is incomplete")
            return {
                "status": "PASS",
                "architecture": {
                    "message_creator": "host Python through J-Link MCP",
                    "temporary_firmware_role": "generic GPIO/SPI executor",
                    "display_logic_in_firmware": False,
                },
                "panel": "Waveshare 2.9-inch V2 / SSD1680 / black-white",
                "wiring": WIRING,
                "jlink_serial": probe,
                "giga_serial": board,
                "bridge": {
                    "firmware_version": deploy["handshake"]["firmware_version"],
                    "source_sha256": deploy["handshake"]["source_sha256"],
                    **bridge_evidence,
                },
                "display": display_evidence,
                "original_flash": {
                    "backup_path": backup["path"],
                    "size": backup["size"],
                    "sha256": backup["sha256"],
                    "restore_flash_operation_id": restore["flash"]["operation_id"],
                    "verify_operation_id": restore["verify"]["operation_id"],
                    "full_byte_verify": restore["ok"],
                },
                "post_restore": {
                    "boot_protection_registers_preserved": True,
                    "m7_reset_to_run": True,
                    "boot_held_m4_released_to_run": True,
                    "reconnectable": after["ok"],
                },
                "audit_chain": audit,
            }


def arguments() -> argparse.Namespace:
    project = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--execute",
        action="store_true",
        help="authorize temporary bridge deployment and verified restoration",
    )
    parser.add_argument("--url", default="http://127.0.0.1:8000/mcp")
    parser.add_argument("--token-file", type=Path, default=Path(".token"))
    parser.add_argument(
        "--driver-source", type=Path, default=project / "epd2in9_v2.cpp"
    )
    parser.add_argument("--probe-serial")
    parser.add_argument("--board-serial")
    parser.add_argument("--timeout", type=float, default=300.0)
    parser.add_argument(
        "--hold-seconds",
        type=float,
        default=0.0,
        help="bounded time to keep PASS visible before restoring original firmware",
    )
    parser.add_argument(
        "--evidence",
        type=Path,
        default=project / "build" / "bridge-pass-evidence.json",
    )
    return parser.parse_args()


def main() -> int:
    args = arguments()
    try:
        evidence = asyncio.run(run(args))
    except (DemoError, OSError, httpx.HTTPError) as exc:
        print(json.dumps({"status": "FAIL", "error": str(exc)}, indent=2))
        return 1
    args.evidence.parent.mkdir(parents=True, exist_ok=True)
    args.evidence.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(evidence, indent=2))
    print(f"Evidence: {args.evidence}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
