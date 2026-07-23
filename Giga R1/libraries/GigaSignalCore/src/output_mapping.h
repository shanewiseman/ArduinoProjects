#ifndef GIGA_LEARNING_OUTPUT_MAPPING_H
#define GIGA_LEARNING_OUTPUT_MAPPING_H

#include <cstdint>

namespace giga_learning {

constexpr std::uint32_t PERMILLE_FULL_SCALE = 1000U;

enum class OutputMappingStatus : std::uint8_t {
  Ok,
  InvalidMaximum,
  PermilleOutOfRange,
};

struct OutputMappingResult {
  OutputMappingStatus status;
  std::uint32_t code;
};

// Convert a requested duty in permille (0..1000) to an output code
// (0..maximum_code). Half-code results round upward. The calculation avoids a
// potentially overflowing maximum_code * requested_permille multiplication.
OutputMappingResult mapPermilleToOutputCode(
    std::uint32_t requested_permille,
    std::uint32_t maximum_code);

const char* outputMappingStatusName(OutputMappingStatus status);

}  // namespace giga_learning

#endif
