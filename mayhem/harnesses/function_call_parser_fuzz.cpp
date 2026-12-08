// Fuzzes xllm's tool-call parsing of model output text through the public
// FunctionCallParser (all registered detectors: qwen25, qwen3_coder, kimi_k2,
// deepseekv3/v32/v4/v41, glm45, glm47, glm5). Byte 0 selects the detector,
// byte 1 selects non-streaming vs streaming and the stream chunk size; the
// rest is the model text.
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "function_call/function_call_parser.h"

namespace {
const char* const kFormats[] = {"qwen25",      "qwen3_coder", "kimi_k2",
                                "deepseekv3",  "deepseekv32", "deepseekv4",
                                "deepseekv41", "glm45",       "glm47",
                                "glm5"};
constexpr size_t kNumFormats = sizeof(kFormats) / sizeof(kFormats[0]);

std::vector<xllm::function_call::JsonTool> make_tools() {
  using xllm::JsonFunction;
  using xllm::JsonTool;
  std::vector<JsonTool> tools;
  tools.emplace_back(
      "function",
      JsonFunction("get_weather", "Get weather",
                   nlohmann::ordered_json::parse(
                       R"({"type":"object","properties":{"location":{"type":"string"},)"
                       R"("unit":{"type":"string","enum":["c","f"]},"days":{"type":"integer"}},)"
                       R"("required":["location"]})")));
  tools.emplace_back(
      "function",
      JsonFunction("calc", "Calculator",
                   nlohmann::ordered_json::parse(
                       R"({"type":"object","properties":{"a":{"type":"number"},)"
                       R"("b":{"type":"number"},"ops":{"type":"array"},"opts":{"type":"object"},)"
                       R"("flag":{"type":"boolean"}}})")));
  return tools;
}
}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 2) return -1;
  static const std::vector<xllm::function_call::JsonTool> tools = make_tools();
  const std::string fmt = kFormats[data[0] % kNumFormats];
  const uint8_t mode = data[1];
  std::string text(reinterpret_cast<const char*>(data) + 2, size - 2);
  // Exceptions escape except around parse_non_stream: upstream's only caller
  // guard is tool_call_response.cpp, which catches around parse_non_stream
  // alone. has_tool_call there, and the streaming callers
  // (chat_response_builder.h, anthropic_service_impl.cpp), catch nothing.
  xllm::function_call::FunctionCallParser parser(tools, fmt);
  if ((mode & 1) == 0) {
    if (parser.has_tool_call(text)) {
      try {
        (void)parser.parse_non_stream(text);
      } catch (const std::exception&) {
      }
    }
  } else {
    const size_t chunk = 1 + (mode >> 1) % 16;
    for (size_t i = 0; i < text.size(); i += chunk) {
      (void)parser.parse_streaming_increment(text.substr(i, chunk));
    }
  }
  return 0;
}
