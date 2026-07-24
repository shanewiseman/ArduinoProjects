#!/usr/bin/env bash

set -Eeuo pipefail

readonly SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
readonly FQBN="arduino:mbed_giga:giga"
readonly BUILD_PATH="${SCRIPT_DIR}/build/arduino"
readonly BIBLE_LINES="${SCRIPT_DIR}/bible_kjv_first_100x42.txt"
readonly READY_PROMPT="ready (42 characters maximum)> "
readonly DEFAULT_PAGE_SECONDS="5"

serial_port="/dev/ttyACM0"
serial_baud="115200"
prompt_timeout_seconds="30"
page_duration_seconds=""
serial_fd=""

usage() {
  cat <<'EOF'
Usage: stream_bible.sh [options]

Compile and upload SimpleTextTerminal, select ten-line batched page mode, and
stream 100 pre-wrapped KJV Genesis lines to the display.

Options:
  --port DEVICE       Serial device (default: /dev/ttyACM0)
  --baud RATE         Serial baud rate (default: 115200)
  --timeout SECONDS   Timeout for each firmware prompt (default: 30)
  --page-seconds N    Seconds each page remains visible (default: 5)
  -h, --help          Show this help
EOF
}

fail() {
  printf 'error: %s\n' "$*" >&2
  exit 1
}

require_unsigned_integer() {
  local value="$1"
  local label="$2"
  [[ "${value}" =~ ^[0-9]+$ ]] ||
    fail "${label} must be an unsigned integer"
}

find_arduino_cli() {
  if [[ -n "${ARDUINO_CLI:-}" ]]; then
    [[ -x "${ARDUINO_CLI}" ]] ||
      fail "ARDUINO_CLI is not executable: ${ARDUINO_CLI}"
    printf '%s\n' "${ARDUINO_CLI}"
    return
  fi

  if command -v arduino-cli >/dev/null 2>&1; then
    command -v arduino-cli
    return
  fi

  if [[ -x "${HOME:-}/.local/bin/arduino-cli" ]]; then
    printf '%s\n' "${HOME:-}/.local/bin/arduino-cli"
    return
  fi

  fail "arduino-cli was not found; install it or set ARDUINO_CLI"
}

wait_for_port() {
  local deadline=$((SECONDS + prompt_timeout_seconds))
  while ((SECONDS < deadline)); do
    if [[ -c "${serial_port}" && -r "${serial_port}" &&
          -w "${serial_port}" ]]; then
      return
    fi
    sleep 0.25
  done
  fail "serial port did not become ready: ${serial_port}"
}

wait_for_text() {
  local expected="$1"
  local context="$2"
  local extra_timeout_seconds="${3:-0}"
  local received=""
  local serial_character=""
  local deadline=$((SECONDS + prompt_timeout_seconds + extra_timeout_seconds))

  while ((SECONDS < deadline)); do
    serial_character=""
    if IFS= read -r -N 1 -t 1 serial_character <&"${serial_fd}"; then
      printf '%s' "${serial_character}"
      received+="${serial_character}"
      if [[ "${received}" == *"${expected}"* ]]; then
        return
      fi
      if ((${#received} > 1024)); then
        received="${received: -512}"
      fi
    fi
  done

  printf '\n' >&2
  fail "timed out waiting for ${context}; expected '${expected}'"
}

send_serial_line() {
  printf '%s\r\n' "$1" >&"${serial_fd}"
}

while (($# > 0)); do
  case "$1" in
    --port)
      (($# >= 2)) || fail "--port requires a device"
      serial_port="$2"
      shift 2
      ;;
    --baud)
      (($# >= 2)) || fail "--baud requires a rate"
      serial_baud="$2"
      shift 2
      ;;
    --timeout)
      (($# >= 2)) || fail "--timeout requires seconds"
      prompt_timeout_seconds="$2"
      shift 2
      ;;
    --page-seconds)
      (($# >= 2)) || fail "--page-seconds requires seconds"
      page_duration_seconds="$2"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      fail "unknown option: $1"
      ;;
  esac
done

require_unsigned_integer "${serial_baud}" "baud"
require_unsigned_integer "${prompt_timeout_seconds}" "timeout"
if [[ -n "${page_duration_seconds}" ]]; then
  require_unsigned_integer "${page_duration_seconds}" "page seconds"
fi
((serial_baud > 0)) || fail "baud must be greater than zero"
((prompt_timeout_seconds > 0)) || fail "timeout must be greater than zero"
if [[ -n "${page_duration_seconds}" ]]; then
  ((${#page_duration_seconds} <= 3)) ||
    fail "page seconds must be between 1 and 255"
  page_duration_value=$((10#${page_duration_seconds}))
  ((page_duration_value >= 1 && page_duration_value <= 255)) ||
    fail "page seconds must be between 1 and 255"
  effective_page_duration_seconds="${page_duration_value}"
else
  effective_page_duration_seconds="${DEFAULT_PAGE_SECONDS}"
fi

[[ -f "${BIBLE_LINES}" ]] || fail "Bible line file is missing: ${BIBLE_LINES}"

line_count="$(wc -l <"${BIBLE_LINES}")"
max_width="$(awk '{ if (length > maximum) maximum = length } END { print maximum + 0 }' \
  "${BIBLE_LINES}")"
[[ "${line_count}" == "100" ]] ||
  fail "Bible line file must contain exactly 100 lines; found ${line_count}"
((max_width <= 42)) ||
  fail "Bible line file contains a line wider than 42 characters"

arduino_cli="$(find_arduino_cli)"

printf 'Compiling and running host tests...\n'
make -C "${SCRIPT_DIR}" verify ARDUINO_CLI="${arduino_cli}"

printf 'Uploading to %s...\n' "${serial_port}"
"${arduino_cli}" upload \
  --fqbn "${FQBN}" \
  --port "${serial_port}" \
  --build-path "${BUILD_PATH}" \
  "${SCRIPT_DIR}"

printf 'Waiting for %s after reset...\n' "${serial_port}"
sleep 1
wait_for_port
# Configure the TTY before opening the persistent session. Otherwise the
# board can print its startup banner while the device still has local echo
# enabled, causing that banner to be reflected back as mode-selection input.
stty -F "${serial_port}" "${serial_baud}" raw -echo -echonl -hupcl
exec {serial_fd}<>"${serial_port}"
# Reapply after open in case the USB CDC driver reset any termios flags.
stty -F "${serial_port}" "${serial_baud}" raw -echo -echonl -hupcl

wait_for_text "mode> " "refresh-mode prompt"
send_serial_line "B"
wait_for_text "page-seconds> " "B-mode page-duration prompt"
send_serial_line "${page_duration_seconds}"
wait_for_text "${READY_PROMPT}" "initial ready prompt"

current_line=0
while IFS= read -r bible_line; do
  ((current_line += 1))
  printf '\n[%03d/100] sending: %s\n' "${current_line}" "${bible_line}"
  send_serial_line "${bible_line}"
  page_hold_timeout=0
  if ((current_line % 10 == 0)); then
    page_hold_timeout="${effective_page_duration_seconds}"
  fi
  wait_for_text "${READY_PROMPT}" "ready prompt after line ${current_line}" \
    "${page_hold_timeout}"
done <"${BIBLE_LINES}"

printf '\nStream complete: sent %d lines in 10 display updates.\n' "${current_line}"
