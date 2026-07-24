// Lesson 08: request and validate one raw ADC observation at a time.
// Wiring: 3V3/GND across a 10 kOhm potentiometer; wiper -> 1 kOhm -> A0.

#include <Arduino.h>

#include "adc_sample.h"

using giga_learning::ValidatedAdcSample;
using giga_learning::adcSampleStatusName;
using giga_learning::validateAdcSample;

constexpr pin_size_t ADC_INPUT_PIN = A0;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;

uint32_t nextSequence = 0;

void printSample(uint32_t sequence, const ValidatedAdcSample& sample) {
  Serial.print(sequence);
  Serial.print(',');
  Serial.print(sample.raw_code);
  Serial.print(',');
  Serial.println(adcSampleStatusName(sample.status));
}

void takeRequestedSample() {
  // Preserve analogRead()'s signed return through the validation boundary.
  const int rawCode = analogRead(ADC_INPUT_PIN);
  const ValidatedAdcSample sample =
      validateAdcSample(rawCode, ADC_RESOLUTION_BITS);

  printSample(nextSequence, sample);
  ++nextSequence;
}

void printHelp() {
  Serial.println("# commands: s = take one sample, ? = show this help");
  Serial.println("# data columns: sequence,raw_code,status");
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  const unsigned long waitStartedAtMs = millis();
  while (!Serial && (millis() - waitStartedAtMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Bounded startup wait only; loop() contains no delay or sampling timer.
  }

  analogReadResolution(ADC_RESOLUTION_BITS);

  // In the pinned core, the first read of a pin lazily constructs and retains
  // its Mbed AnalogIn object. Keep that one-time setup conversion outside the
  // learner-requested sequence; do not interpret it as a calibration step.
  const int warmupRawCode = analogRead(ADC_INPUT_PIN);
  const ValidatedAdcSample warmup =
      validateAdcSample(warmupRawCode, ADC_RESOLUTION_BITS);

  Serial.println("# Lesson 08 triggered raw ADC observer");
  Serial.print("# warmup raw_code=");
  Serial.print(warmup.raw_code);
  Serial.print(" status=");
  Serial.println(adcSampleStatusName(warmup.status));
  printHelp();
  Serial.println("sequence,raw_code,status");
}

void loop() {
  if (Serial.available() <= 0) {
    return;
  }

  const char command = static_cast<char>(Serial.read());
  switch (command) {
    case 's':
    case 'S':
      takeRequestedSample();
      break;
    case '?':
      printHelp();
      break;
    case '\r':
    case '\n':
    case ' ':
    case '\t':
      break;
    default:
      Serial.print("# unknown_command ascii=");
      Serial.println(static_cast<unsigned int>(
          static_cast<unsigned char>(command)));
      break;
  }
}
