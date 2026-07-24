ARDUINO_CLI ?= $(or $(shell command -v arduino-cli 2>/dev/null),$(wildcard $(HOME)/.local/bin/arduino-cli),arduino-cli)
FQBN ?= arduino:mbed_giga:giga
HOST_CXX ?= c++
BUILD_DIR ?= build
HOST_TEST_BINARY := $(BUILD_DIR)/host-tests/simple_text_terminal_tests
ARDUINO_BUILD_DIR := $(BUILD_DIR)/arduino
BIBLE_LINES := bible_kjv_first_100x42.txt
STREAM_SCRIPT := stream_bible.sh

HOST_SOURCES := \
	terminal_buffer.cpp \
	refresh_policy.cpp \
	framebuffer.cpp \
	font_5x8.cpp \
	host_tests/simple_text_terminal_tests.cpp

HOST_HEADERS := \
	terminal_buffer.h \
	refresh_policy.h \
	framebuffer.h \
	font_5x8.h

.PHONY: test-host test-stream-assets compile verify

test-host: $(HOST_TEST_BINARY)
	@echo 'Running SimpleTextTerminal host tests'
	@$(HOST_TEST_BINARY)

$(HOST_TEST_BINARY): $(HOST_SOURCES) $(HOST_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CXX) -std=c++17 -Wall -Wextra -Werror -pedantic \
		-I. $(HOST_SOURCES) -o $@

test-stream-assets:
	@bash -n $(STREAM_SCRIPT)
	@test -x $(STREAM_SCRIPT) || { \
		echo '$(STREAM_SCRIPT) must be executable'; \
		exit 1; \
	}
	@awk 'length($$0) > 42 { bad_width = 1 } \
		END { exit (NR == 100 && !bad_width) ? 0 : 1 }' $(BIBLE_LINES) || { \
		echo '$(BIBLE_LINES) must be exactly 100 lines of at most 42 characters'; \
		exit 1; \
	}
	@echo 'Bible stream script and text fixture passed validation'

compile:
	@command -v $(ARDUINO_CLI) >/dev/null 2>&1 || { \
		echo 'arduino-cli was not found on PATH'; \
		exit 127; \
	}
	@mkdir -p $(ARDUINO_BUILD_DIR)
	$(ARDUINO_CLI) compile \
		--warnings all \
		--fqbn $(FQBN) \
		--build-path $(ARDUINO_BUILD_DIR) \
		.

verify: test-host test-stream-assets compile
