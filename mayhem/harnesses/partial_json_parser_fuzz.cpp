// Fuzzes xllm's incomplete-JSON parser (used on streamed tool-call arguments):
// partial_json_loads with fuzz-chosen Allow flags, and is_complete_json.
// Bytes 0-1 are the Allow bitmask; the rest is the JSON prefix.
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>

#include "core/util/partial_json_parser.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 2) return -1;
  using xllm::partial_json::Allow;
  const int32_t bits = (static_cast<int32_t>(data[0]) |
                        (static_cast<int32_t>(data[1]) << 8)) &
                       static_cast<int32_t>(Allow::ALL);
  std::string input(reinterpret_cast<const char*>(data) + 2, size - 2);
  try {
    auto result =
        xllm::partial_json::partial_json_loads(input, static_cast<Allow>(bits));
    (void)std::get<0>(result).dump();
  } catch (const std::exception&) {
  }
  try {
    (void)xllm::partial_json::is_complete_json(input);
  } catch (const std::exception&) {
  }
  return 0;
}
