// Fuzzes xllm's reasoning ("<think>") splitting of model output through the
// public ReasoningParser, for every registered detector. Byte 0 selects the
// detector, byte 1 selects stream/non-stream, stream_reasoning,
// force_reasoning and the chunk size; the rest is the model text.
#include <cstddef>
#include <cstdint>
#include <string>

#include "parser/reasoning_parser.h"

namespace {
// Names registered in parser/detector_registry.cpp (an unknown name is a
// LOG(FATAL) configuration error, not an input).
const char* const kDetectors[] = {
    "deepseek-r1", "deepseek-v3",    "glm45",           "glm47",
    "glm5",        "deepseek-v4",    "kimi",            "kimi_k25",
    "qwen3",       "qwen35",         "qwen3-thinking",  "qwen35-thinking",
    "step3"};
constexpr size_t kNum = sizeof(kDetectors) / sizeof(kDetectors[0]);
}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 2) return -1;
  const std::string name = kDetectors[data[0] % kNum];
  const uint8_t mode = data[1];
  const bool stream = mode & 1;
  const bool stream_reasoning = mode & 2;
  const bool force_reasoning = mode & 4;
  std::string text(reinterpret_cast<const char*>(data) + 2, size - 2);
  // No catch: upstream's callers (chat_response_builder.h,
  // anthropic_service_impl.cpp) catch nothing around the reasoning parser.
  xllm::ReasoningParser parser(name, stream_reasoning, force_reasoning);
  if (!stream) {
    (void)parser.parse_non_stream(text);
  } else {
    const size_t chunk = 1 + (mode >> 3) % 16;
    for (size_t i = 0; i < text.size(); i += chunk) {
      (void)parser.parse_stream_chunk(text.substr(i, chunk));
    }
  }
  return 0;
}
