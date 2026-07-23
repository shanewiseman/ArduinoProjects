#include "output_mapping.h"

namespace giga_learning {

OutputMappingResult mapPermilleToOutputCode(
    std::uint32_t requested_permille,
    std::uint32_t maximum_code) {
  if (maximum_code == 0U) {
    return OutputMappingResult{OutputMappingStatus::InvalidMaximum, 0U};
  }

  if (requested_permille > PERMILLE_FULL_SCALE) {
    return OutputMappingResult{
        OutputMappingStatus::PermilleOutOfRange, 0U};
  }

  // Decompose maximum_code before multiplication. With a valid permille:
  //   maximum_whole * requested_permille <= maximum_code
  //   maximum_remainder * requested_permille <= 999,000
  // so every intermediate fits in uint32_t, even when maximum_code is
  // UINT32_MAX.
  const std::uint32_t maximum_whole =
      maximum_code / PERMILLE_FULL_SCALE;
  const std::uint32_t maximum_remainder =
      maximum_code % PERMILLE_FULL_SCALE;
  const std::uint32_t whole_codes =
      maximum_whole * requested_permille;
  const std::uint32_t remainder_numerator =
      maximum_remainder * requested_permille;
  const std::uint32_t rounded_remainder_codes =
      (remainder_numerator + (PERMILLE_FULL_SCALE / 2U)) /
      PERMILLE_FULL_SCALE;

  return OutputMappingResult{
      OutputMappingStatus::Ok, whole_codes + rounded_remainder_codes};
}

const char* outputMappingStatusName(OutputMappingStatus status) {
  switch (status) {
    case OutputMappingStatus::Ok:
      return "OK";
    case OutputMappingStatus::InvalidMaximum:
      return "INVALID_MAXIMUM";
    case OutputMappingStatus::PermilleOutOfRange:
      return "PERMILLE_OUT_OF_RANGE";
  }

  return "INVALID_STATUS";
}

}  // namespace giga_learning
