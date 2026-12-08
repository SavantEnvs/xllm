// Fuzzes xllm's hand-written JSON preprocessing of raw HTTP request bodies:
// the OpenAI chat (LLM / VLM) and Anthropic preprocessors, the completion
// prompt preprocessor, the fast-path scanners and the chat Struct-span
// locator. Byte 0 selects the entry point; the rest is the request body.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "api_service/chat_json_parser.h"
#include "api_service/chat_struct_spans.h"
#include "api_service/completion_json_parser.h"
#include "api_service/json_fast_path.h"
#include "api_service/serving_mode.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return -1;
  const uint8_t sel = data[0] % 4;
  std::string body(reinterpret_cast<const char*>(data) + 1, size - 1);
  std::string_view view(body);
  // No catch: api_service.cpp calls these with no try/catch (the
  // preprocessors catch their own nlohmann errors internally).
  switch (sel) {
    case 0:
      (void)xllm::llm_chat_fast_path(view);
      (void)xllm::ChatJsonParser::get(xllm::ServingMode::LLM).preprocess(body);
      break;
    case 1:
      (void)xllm::ChatJsonParser::get(xllm::ServingMode::VLM).preprocess(body);
      break;
    case 2:
      (void)xllm::ChatJsonParser::anthropic().preprocess(body);
      break;
    default:
      (void)xllm::completion_prompt_fast_path(view);
      (void)xllm::preprocess_completion_prompt(body);
      break;
  }
  (void)xllm::locate_chat_struct_members(view);
  return 0;
}
