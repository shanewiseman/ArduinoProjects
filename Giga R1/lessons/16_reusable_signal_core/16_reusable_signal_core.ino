// Lesson 16: use the extracted hardware-independent Stage 2 policies through
// one public library boundary. This sketch touches A0 and Serial only; output
// codes remain observable intent and are not committed to pins.

#include <Arduino.h>

#include <GigaSignalCore.h>

constexpr pin_size_t ADC_INPUT_PIN = A0;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr std::uint32_t ADC_MAXIMUM_CODE = 4095U;
constexpr std::uint32_t PWM_MAXIMUM_CODE = 4095U;
constexpr std::uint32_t DAC_MAXIMUM_CODE = 4095U;
constexpr double FILTER_ALPHA = 0.2;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr std::uint32_t SERIAL_WAIT_TIMEOUT_MS = 2000U;

// This record is structural demonstration data, not a measured calibration.
constexpr giga_learning::LinearCalibration NOMINAL_CALIBRATION{
    0U, 4095U, 0, 3300000};

giga_learning::SignalPipelineModel pipeline =
    giga_learning::makeSignalPipeline(
        NOMINAL_CALIBRATION,
        FILTER_ALPHA,
        ADC_MAXIMUM_CODE,
        PWM_MAXIMUM_CODE,
        DAC_MAXIMUM_CODE);

std::uint32_t rejected_command_count = 0U;

void incrementSaturating(std::uint32_t& value) {
  if (value != UINT32_MAX) {
    ++value;
  }
}

giga_learning::ValidatedAdcSample readA0() {
  return giga_learning::validateAdcSample(
      analogRead(ADC_INPUT_PIN), ADC_RESOLUTION_BITS);
}

void printHelp() {
  Serial.println("COMMANDS one_byte_each");
  Serial.println("  s -> read A0 once and run the shared core");
  Serial.println("  r -> reset valid pipeline/filter history");
  Serial.println("  p -> print pipeline state without sampling");
  Serial.println("  ? -> help");
  Serial.println("  CR/LF -> ignored");
}

void printPipelineState() {
  Serial.print("STATE pipeline=");
  Serial.print(pipeline.state == giga_learning::SignalPipelineState::Ready
                   ? "READY"
                   : "FAULT");
  Serial.print(" fault=");
  Serial.print(giga_learning::signalPipelineFaultName(pipeline.fault));
  Serial.print(" attempts=");
  Serial.print(pipeline.input_attempt_count);
  Serial.print(" accepted=");
  Serial.print(pipeline.accepted_input_count);
  Serial.print(" rejected=");
  Serial.print(pipeline.rejected_input_count);
  Serial.print(" filter_initialized=");
  Serial.print(pipeline.filter.initialized ? 1 : 0);
  Serial.print(" rejected_commands=");
  Serial.println(rejected_command_count);
}

void printStep(const giga_learning::ValidatedAdcSample& sample,
               const giga_learning::SignalPipelineStep& step) {
  Serial.print("STEP,");
  Serial.print(step.model.input_attempt_count);
  Serial.print(',');
  Serial.print(sample.raw_code);
  Serial.print(',');
  Serial.print(giga_learning::adcSampleStatusName(sample.status));
  Serial.print(',');
  Serial.print(giga_learning::signalPipelineStepStatusName(step.status));
  Serial.print(',');
  Serial.print(giga_learning::signalPipelineFaultName(step.model.fault));
  Serial.print(',');
  if (step.has_measurement) {
    Serial.print(step.calibrated_microvolts);
    Serial.print(',');
    Serial.print(step.filtered_microvolts, 1);
  } else {
    Serial.print("NA,NA");
  }
  Serial.print(',');
  Serial.print(step.requested_permille);
  Serial.print(',');
  Serial.print(step.pwm_code);
  Serial.print(',');
  Serial.print(step.dac_code);
  Serial.print(',');
  Serial.println(giga_learning::signalOutputActionName(step.output_action));
}

void sampleOnce() {
  const giga_learning::ValidatedAdcSample sample = readA0();
  const giga_learning::SignalPipelineStep step =
      giga_learning::processSignalSample(pipeline, sample);
  pipeline = step.model;
  printStep(sample, step);
}

void resetPipeline() {
  pipeline = giga_learning::resetSignalPipeline(pipeline);
  Serial.print("RESET state=");
  Serial.print(pipeline.state == giga_learning::SignalPipelineState::Ready
                   ? "READY"
                   : "FAULT");
  Serial.print(" fault=");
  Serial.println(giga_learning::signalPipelineFaultName(pipeline.fault));
}

void serviceOneCommand() {
  if (Serial.available() <= 0) {
    return;
  }

  const char command = static_cast<char>(Serial.read());
  switch (command) {
    case 's':
      sampleOnce();
      return;
    case 'r':
      resetPipeline();
      return;
    case 'p':
      printPipelineState();
      return;
    case '?':
      printHelp();
      return;
    case '\r':
    case '\n':
      return;
    default:
      incrementSaturating(rejected_command_count);
      Serial.print("REJECTED command_ascii=");
      Serial.println(static_cast<unsigned int>(
          static_cast<unsigned char>(command)));
      return;
  }
}

void setup() {
  analogReadResolution(ADC_RESOLUTION_BITS);
  const giga_learning::ValidatedAdcSample warmup = readA0();

  Serial.begin(SERIAL_BAUD);
  const std::uint32_t wait_started_at_ms = millis();
  while (!Serial &&
         static_cast<std::uint32_t>(millis() - wait_started_at_ms) <
             SERIAL_WAIT_TIMEOUT_MS) {
    // One bounded startup wait; loop() contains no blocking wait.
  }

  Serial.println("READY lesson=16 REUSABLE_SIGNAL_CORE");
  Serial.print("WARMUP raw_api_result=");
  Serial.print(warmup.raw_code);
  Serial.print(" status=");
  Serial.println(giga_learning::adcSampleStatusName(warmup.status));
  Serial.println(
      "CONFIG source=GigaSignalCore calibration=NOMINAL_PLACEHOLDER "
      "hardware_outputs=NONE");
  Serial.println(
      "STEP,attempt,raw_api_result,adc_status,pipeline_status,"
      "pipeline_fault,calibrated_uv,filtered_uv,permille,pwm_intent_code,"
      "dac_intent_code,output_action");
  printPipelineState();
  printHelp();
}

void loop() {
  serviceOneCommand();
}
