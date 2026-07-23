ARDUINO_CLI ?= arduino-cli
ARDUINO_CLI_FLAGS ?=
FQBN ?= arduino:mbed_giga:giga
ARDUINO_LIBRARIES ?= libraries
HOST_CXX ?= c++
HOST_CXXFLAGS ?= -std=c++14 -Wall -Wextra -Wpedantic -Werror
HOST_TEST_BUILD_DIR ?= build/host-tests
ARDUINO_BUILD_DIR ?= build/arduino

SKETCHES := \
	lessons/00_board_checkout \
	lessons/01_timing_without_blocking \
	lessons/02_serial_command_console \
	lessons/03_raw_button_observer \
	lessons/04_debounced_button \
	lessons/05_traffic_light_fsm \
	lessons/06_press_duration_events \
	lessons/07_measured_loop_budget \
	lessons/08_adc_observer \
	lessons/09_quantization_statistics \
	lessons/10_periodic_analog_sampling \
	lessons/11_two_point_calibration \
	lessons/12_stateful_filtering \
	lessons/13_pwm_is_switched_time \
	lessons/14_true_dac_output \
	lessons/15_calibrated_signal_console \
	lessons/16_reusable_signal_core \
	lessons/17_fake_driven_application \
	lessons/18_layered_signal_firmware

SIGNAL_CORE_SOURCES := \
	libraries/GigaSignalCore/src/adc_sample.cpp \
	libraries/GigaSignalCore/src/sample_schedule.cpp \
	libraries/GigaSignalCore/src/linear_calibration.cpp \
	libraries/GigaSignalCore/src/one_pole_filter.cpp \
	libraries/GigaSignalCore/src/output_mapping.cpp \
	libraries/GigaSignalCore/src/signal_pipeline.cpp

SIGNAL_APPLICATION_SOURCES := \
	libraries/GigaSignalApplication/src/signal_application.cpp

STAGE3_CORE_FILES := \
	adc_sample.h \
	adc_sample.cpp \
	sample_schedule.h \
	sample_schedule.cpp \
	linear_calibration.h \
	linear_calibration.cpp \
	one_pole_filter.h \
	one_pole_filter.cpp \
	output_mapping.h \
	output_mapping.cpp \
	signal_pipeline.h \
	signal_pipeline.cpp

STAGE3_LIBRARY_FILES := \
	$(wildcard libraries/GigaSignalCore/src/*.h) \
	$(wildcard libraries/GigaSignalCore/src/*.cpp) \
	$(wildcard libraries/GigaSignalApplication/src/*.h) \
	$(wildcard libraries/GigaSignalApplication/src/*.cpp)

DEBOUNCER_COPIES := \
	lessons/05_traffic_light_fsm/button_debouncer.h \
	lessons/06_press_duration_events/button_debouncer.h \
	lessons/07_measured_loop_budget/button_debouncer.h

TRAFFIC_HEADER_COPIES := \
	lessons/07_measured_loop_budget/traffic_controller.h

TRAFFIC_SOURCE_COPIES := \
	lessons/07_measured_loop_budget/traffic_controller.cpp

PRESS_DURATION_HEADER_COPIES := \
	lessons/07_measured_loop_budget/press_duration.h

PRESS_DURATION_SOURCE_COPIES := \
	lessons/07_measured_loop_budget/press_duration.cpp

ADC_HEADER_COPIES := \
	lessons/09_quantization_statistics/adc_sample.h \
	lessons/10_periodic_analog_sampling/adc_sample.h \
	lessons/11_two_point_calibration/adc_sample.h \
	lessons/12_stateful_filtering/adc_sample.h \
	lessons/14_true_dac_output/adc_sample.h \
	lessons/15_calibrated_signal_console/adc_sample.h

ADC_SOURCE_COPIES := \
	lessons/09_quantization_statistics/adc_sample.cpp \
	lessons/10_periodic_analog_sampling/adc_sample.cpp \
	lessons/11_two_point_calibration/adc_sample.cpp \
	lessons/12_stateful_filtering/adc_sample.cpp \
	lessons/14_true_dac_output/adc_sample.cpp \
	lessons/15_calibrated_signal_console/adc_sample.cpp

SCHEDULE_HEADER_COPIES := \
	lessons/12_stateful_filtering/sample_schedule.h \
	lessons/15_calibrated_signal_console/sample_schedule.h

SCHEDULE_SOURCE_COPIES := \
	lessons/12_stateful_filtering/sample_schedule.cpp \
	lessons/15_calibrated_signal_console/sample_schedule.cpp

CALIBRATION_HEADER_COPIES := \
	lessons/12_stateful_filtering/linear_calibration.h \
	lessons/15_calibrated_signal_console/linear_calibration.h

CALIBRATION_SOURCE_COPIES := \
	lessons/12_stateful_filtering/linear_calibration.cpp \
	lessons/15_calibrated_signal_console/linear_calibration.cpp

FILTER_HEADER_COPIES := \
	lessons/15_calibrated_signal_console/one_pole_filter.h

FILTER_SOURCE_COPIES := \
	lessons/15_calibrated_signal_console/one_pole_filter.cpp

OUTPUT_MAPPING_HEADER_COPIES := \
	lessons/14_true_dac_output/output_mapping.h \
	lessons/15_calibrated_signal_console/output_mapping.h

OUTPUT_MAPPING_SOURCE_COPIES := \
	lessons/14_true_dac_output/output_mapping.cpp \
	lessons/15_calibrated_signal_console/output_mapping.cpp

OUTPUT_CONTROLLER_HEADER_COPIES := \
	lessons/14_true_dac_output/output_controller.h

OUTPUT_CONTROLLER_SOURCE_COPIES := \
	lessons/14_true_dac_output/output_controller.cpp

.PHONY: help compile test-debouncer test-traffic test-press-duration \
	test-loop-budget test-adc test-quantization test-sample-schedule \
	test-calibration test-filter test-pwm test-dac test-signal-console \
	test-reusable-core test-signal-application test-host \
	check-lesson-copies check-stage3-core-extraction \
	check-stage3-dependencies verify versions

help:
	@echo 'make compile   Compile every implemented lesson'
	@echo 'make test-debouncer Run only the Lesson 04 native tests'
	@echo 'make test-traffic   Run only the Lesson 05 native tests'
	@echo 'make test-press-duration Run only the Lesson 06 native tests'
	@echo 'make test-loop-budget Run the Lesson 07 policy/integration tests'
	@echo 'make test-adc Run the Lesson 08 signed ADC-boundary tests'
	@echo 'make test-quantization Run the Lesson 09 finite-batch tests'
	@echo 'make test-sample-schedule Run the Lesson 10 schedule tests'
	@echo 'make test-calibration Run the Lesson 11 calibration/provenance tests'
	@echo 'make test-filter Run the Lesson 12 one-pole-filter tests'
	@echo 'make test-pwm Run the Lesson 13 mapping/controller/protocol tests'
	@echo 'make test-dac Run the Lesson 14 mapping/controller/protocol tests'
	@echo 'make test-signal-console Run the Lesson 15 pipeline tests'
	@echo 'make test-reusable-core Verify and test the Lesson 16 extraction'
	@echo 'make test-signal-application Run the Lesson 17/18 fake-port tests'
	@echo 'make check-stage3-dependencies Reject Arduino effects in libraries'
	@echo 'make test-host Run all native hardware-independent tests'
	@echo 'make verify    Run host tests, then compile every lesson'
	@echo 'make versions  Show Arduino CLI and installed core versions'
	@echo 'Variables: ARDUINO_CLI=/path/to/arduino-cli FQBN=vendor:arch:board'
	@echo 'Optional: ARDUINO_CLI_FLAGS="--config-dir /isolated/data"'
	@echo 'Optional: ARDUINO_LIBRARIES=/path/to/course/libraries'
	@echo 'Build outputs: ARDUINO_BUILD_DIR=build/arduino'

compile:
	@command -v "$(ARDUINO_CLI)" >/dev/null 2>&1 || { \
		echo 'arduino-cli was not found; follow docs/setup.md'; \
		exit 127; \
	}
	@mkdir -p "$(ARDUINO_BUILD_DIR)"
	@set -e; for sketch in $(SKETCHES); do \
		sketch_name=$${sketch##*/}; \
		echo "Compiling $$sketch"; \
		"$(ARDUINO_CLI)" $(ARDUINO_CLI_FLAGS) compile --warnings all \
			--libraries "$(ARDUINO_LIBRARIES)" \
			--build-path "$(ARDUINO_BUILD_DIR)/$$sketch_name" \
			--fqbn "$(FQBN)" "$$sketch"; \
	done

check-stage3-core-extraction:
	@set -e; for name in $(STAGE3_CORE_FILES); do \
		cmp -s "lessons/15_calibrated_signal_console/$$name" \
			"libraries/GigaSignalCore/src/$$name" || { \
			echo "Stage 3 extraction drifted from Lesson 15: $$name"; \
			exit 1; \
		}; \
	done

check-stage3-dependencies:
	@awk 'BEGIN { bad = 0 } \
		!/^[[:space:]]*\/\// && \
		(/#[[:space:]]*include[[:space:]]*[<"]Arduino\.h/ || \
		 /analogRead[[:space:]]*\(/ || \
		 /analogWrite[[:space:]]*\(/ || \
		 /micros[[:space:]]*\(/ || \
		 /Serial\./) { \
			print FILENAME ":" FNR ":" $$0; \
			bad = 1; \
		} \
		END { exit bad }' $(STAGE3_LIBRARY_FILES) || { \
			echo 'Arduino effect leaked into a Stage 3 library'; \
			exit 1; \
		}

check-lesson-copies:
	@set -e; for copy in $(DEBOUNCER_COPIES); do \
		cmp -s lessons/04_debounced_button/button_debouncer.h "$$copy" || { \
			echo "Debouncer copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(TRAFFIC_HEADER_COPIES); do \
		cmp -s lessons/05_traffic_light_fsm/traffic_controller.h "$$copy" || { \
			echo "Traffic-controller header drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(TRAFFIC_SOURCE_COPIES); do \
		cmp -s lessons/05_traffic_light_fsm/traffic_controller.cpp "$$copy" || { \
			echo "Traffic-controller source drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(PRESS_DURATION_HEADER_COPIES); do \
		cmp -s lessons/06_press_duration_events/press_duration.h "$$copy" || { \
			echo "Press-duration header drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(PRESS_DURATION_SOURCE_COPIES); do \
		cmp -s lessons/06_press_duration_events/press_duration.cpp "$$copy" || { \
			echo "Press-duration source drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(ADC_HEADER_COPIES); do \
		cmp -s lessons/08_adc_observer/adc_sample.h "$$copy" || { \
			echo "ADC header copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(ADC_SOURCE_COPIES); do \
		cmp -s lessons/08_adc_observer/adc_sample.cpp "$$copy" || { \
			echo "ADC source copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(SCHEDULE_HEADER_COPIES); do \
		cmp -s lessons/10_periodic_analog_sampling/sample_schedule.h "$$copy" || { \
			echo "Schedule header copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(SCHEDULE_SOURCE_COPIES); do \
		cmp -s lessons/10_periodic_analog_sampling/sample_schedule.cpp "$$copy" || { \
			echo "Schedule source copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(CALIBRATION_HEADER_COPIES); do \
		cmp -s lessons/11_two_point_calibration/linear_calibration.h "$$copy" || { \
			echo "Calibration header copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(CALIBRATION_SOURCE_COPIES); do \
		cmp -s lessons/11_two_point_calibration/linear_calibration.cpp "$$copy" || { \
			echo "Calibration source copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(FILTER_HEADER_COPIES); do \
		cmp -s lessons/12_stateful_filtering/one_pole_filter.h "$$copy" || { \
			echo "Filter header copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(FILTER_SOURCE_COPIES); do \
		cmp -s lessons/12_stateful_filtering/one_pole_filter.cpp "$$copy" || { \
			echo "Filter source copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(OUTPUT_MAPPING_HEADER_COPIES); do \
		cmp -s lessons/13_pwm_is_switched_time/output_mapping.h "$$copy" || { \
			echo "Output-mapping header copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(OUTPUT_MAPPING_SOURCE_COPIES); do \
		cmp -s lessons/13_pwm_is_switched_time/output_mapping.cpp "$$copy" || { \
			echo "Output-mapping source copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(OUTPUT_CONTROLLER_HEADER_COPIES); do \
		cmp -s lessons/13_pwm_is_switched_time/output_controller.h "$$copy" || { \
			echo "Output-controller header copy drifted: $$copy"; \
			exit 1; \
		}; \
	done
	@set -e; for copy in $(OUTPUT_CONTROLLER_SOURCE_COPIES); do \
		cmp -s lessons/13_pwm_is_switched_time/output_controller.cpp "$$copy" || { \
			echo "Output-controller source copy drifted: $$copy"; \
			exit 1; \
		}; \
	done

test-debouncer:
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running debounce tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		lessons/04_debounced_button/host_tests/debouncer_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/debouncer_tests"
	@"$(HOST_TEST_BUILD_DIR)/debouncer_tests"

test-traffic: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running traffic controller tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/05_traffic_light_fsm \
		lessons/05_traffic_light_fsm/traffic_controller.cpp \
		lessons/05_traffic_light_fsm/host_tests/traffic_controller_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/traffic_controller_tests"
	@"$(HOST_TEST_BUILD_DIR)/traffic_controller_tests"

test-press-duration: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running press-duration tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/06_press_duration_events \
		lessons/06_press_duration_events/press_duration.cpp \
		lessons/06_press_duration_events/host_tests/press_duration_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/press_duration_tests"
	@"$(HOST_TEST_BUILD_DIR)/press_duration_tests"

test-loop-budget: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running service-budget tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/07_measured_loop_budget \
		lessons/07_measured_loop_budget/service_budget.cpp \
		lessons/07_measured_loop_budget/host_tests/service_budget_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/service_budget_tests"
	@"$(HOST_TEST_BUILD_DIR)/service_budget_tests"
	@echo 'Building and running Lesson 07 integration tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/07_measured_loop_budget \
		lessons/07_measured_loop_budget/gesture_routing.cpp \
		lessons/07_measured_loop_budget/press_duration.cpp \
		lessons/07_measured_loop_budget/traffic_controller.cpp \
		lessons/07_measured_loop_budget/host_tests/integration_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/lesson07_integration_tests"
	@"$(HOST_TEST_BUILD_DIR)/lesson07_integration_tests"

test-adc: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running signed ADC-boundary tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/08_adc_observer \
		lessons/08_adc_observer/adc_sample.cpp \
		lessons/08_adc_observer/host_tests/adc_sample_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/adc_sample_tests"
	@"$(HOST_TEST_BUILD_DIR)/adc_sample_tests"

test-quantization: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running finite-batch statistics tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/09_quantization_statistics \
		lessons/09_quantization_statistics/adc_sample.cpp \
		lessons/09_quantization_statistics/sample_batch.cpp \
		lessons/09_quantization_statistics/host_tests/quantization_statistics_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/quantization_statistics_tests"
	@"$(HOST_TEST_BUILD_DIR)/quantization_statistics_tests"

test-sample-schedule: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running anchored sample-schedule tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/10_periodic_analog_sampling \
		lessons/10_periodic_analog_sampling/sample_schedule.cpp \
		lessons/10_periodic_analog_sampling/host_tests/sample_schedule_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/sample_schedule_tests"
	@"$(HOST_TEST_BUILD_DIR)/sample_schedule_tests"

test-calibration: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running calibration/provenance tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/11_two_point_calibration \
		lessons/11_two_point_calibration/linear_calibration.cpp \
		lessons/11_two_point_calibration/calibration_provenance.cpp \
		lessons/11_two_point_calibration/host_tests/linear_calibration_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/linear_calibration_tests"
	@"$(HOST_TEST_BUILD_DIR)/linear_calibration_tests"

test-filter: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running one-pole-filter tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/12_stateful_filtering \
		lessons/12_stateful_filtering/one_pole_filter.cpp \
		lessons/12_stateful_filtering/host_tests/one_pole_filter_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/one_pole_filter_tests"
	@"$(HOST_TEST_BUILD_DIR)/one_pole_filter_tests"

test-pwm: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running PWM mapping/controller/protocol tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/13_pwm_is_switched_time \
		lessons/13_pwm_is_switched_time/output_mapping.cpp \
		lessons/13_pwm_is_switched_time/output_controller.cpp \
		lessons/13_pwm_is_switched_time/pwm_command.cpp \
		lessons/13_pwm_is_switched_time/host_tests/output_mapping_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/pwm_output_tests"
	@"$(HOST_TEST_BUILD_DIR)/pwm_output_tests"

test-dac: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running DAC mapping/controller/protocol tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/14_true_dac_output \
		lessons/14_true_dac_output/output_mapping.cpp \
		lessons/14_true_dac_output/output_controller.cpp \
		lessons/14_true_dac_output/dac_command.cpp \
		lessons/14_true_dac_output/host_tests/dac_output_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/dac_output_tests"
	@"$(HOST_TEST_BUILD_DIR)/dac_output_tests"

test-signal-console: check-lesson-copies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running calibrated signal-pipeline tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilessons/15_calibrated_signal_console \
		lessons/15_calibrated_signal_console/adc_sample.cpp \
		lessons/15_calibrated_signal_console/linear_calibration.cpp \
		lessons/15_calibrated_signal_console/one_pole_filter.cpp \
		lessons/15_calibrated_signal_console/output_mapping.cpp \
		lessons/15_calibrated_signal_console/signal_pipeline.cpp \
		lessons/15_calibrated_signal_console/host_tests/signal_pipeline_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/signal_pipeline_tests"
	@"$(HOST_TEST_BUILD_DIR)/signal_pipeline_tests"

test-reusable-core: check-stage3-core-extraction check-stage3-dependencies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building Lesson 15 pipeline tests against the extracted core'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilibraries/GigaSignalCore/src \
		$(SIGNAL_CORE_SOURCES) \
		lessons/15_calibrated_signal_console/host_tests/signal_pipeline_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/reusable_signal_core_tests"
	@"$(HOST_TEST_BUILD_DIR)/reusable_signal_core_tests"

test-signal-application: check-stage3-core-extraction check-stage3-dependencies
	@mkdir -p "$(HOST_TEST_BUILD_DIR)"
	@echo 'Building and running injected signal-application tests'
	@"$(HOST_CXX)" $(HOST_CXXFLAGS) \
		-Ilibraries/GigaSignalCore/src \
		-Ilibraries/GigaSignalApplication/src \
		$(SIGNAL_CORE_SOURCES) \
		$(SIGNAL_APPLICATION_SOURCES) \
		libraries/GigaSignalApplication/test/signal_application_tests.cpp \
		-o "$(HOST_TEST_BUILD_DIR)/signal_application_tests"
	@"$(HOST_TEST_BUILD_DIR)/signal_application_tests"

test-host: check-lesson-copies test-debouncer test-traffic \
	test-press-duration test-loop-budget test-adc test-quantization \
	test-sample-schedule test-calibration test-filter test-pwm test-dac \
	test-signal-console test-reusable-core test-signal-application

# Keep the verification phases ordered even when the caller uses `make -j`.
verify: test-host
	@$(MAKE) --no-print-directory compile

versions:
	@"$(ARDUINO_CLI)" $(ARDUINO_CLI_FLAGS) version
	@"$(ARDUINO_CLI)" $(ARDUINO_CLI_FLAGS) core list
