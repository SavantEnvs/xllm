// Fuzzes xllm's OpenAI request-body normalizer, normalize_openai_request(),
// which api_service.cpp runs first on the raw HTTP attachment of
// /v1/completions, /v1/chat/completions and /v1/embeddings (nlohmann parse +
// tools / tool_choice / sampling / prompt validation and rewriting). A body it
// accepts is then fed on the way api_service.cpp chains it: chat bodies through
// ChatJsonParser::preprocess and decode_chat_request, completion bodies through
// the completion prompt preprocessor. Exceptions are not caught: the
// normalizer catches nlohmann's itself and api_service.cpp catches none. Byte 0 selects the endpoint (and, for
// chat, LLM vs VLM); the rest is the HTTP body.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "api_service/chat_json_parser.h"
#include "api_service/chat_request_decoder.h"
#include "api_service/completion_json_parser.h"
#include "api_service/openai_request.h"
#include "api_service/serving_mode.h"
#include "chat.pb.h"
#include "multimodal.pb.h"

using xllm::api_service::OpenAIEndpoint;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return -1;
  static constexpr OpenAIEndpoint kEndpoints[] = {
      OpenAIEndpoint::CHAT, OpenAIEndpoint::COMPLETION,
      OpenAIEndpoint::EMBEDDING, OpenAIEndpoint::MM_EMBEDDING};
  const OpenAIEndpoint ep = kEndpoints[data[0] % 4];
  const bool vlm = (data[0] >> 2) & 1;
  std::string body(reinterpret_cast<const char*>(data) + 1, size - 1);
  std::string error_param;
  bool schema_error = false;
  auto [status, normalized] = xllm::api_service::normalize_openai_request(
      std::move(body), ep, "default-model", &error_param, &schema_error);
  if (!status.ok()) return 0;
  if (ep == OpenAIEndpoint::CHAT) {
    auto [pst, processed] =
        xllm::ChatJsonParser::get(vlm ? xllm::ServingMode::VLM
                                      : xllm::ServingMode::LLM)
            .preprocess(std::move(normalized));
    if (!pst.ok()) return 0;
    if (vlm) {
      xllm::proto::MMChatRequest req;
      if (xllm::decode_chat_request(std::move(processed), &req).ok())
        (void)req.ByteSizeLong();
    } else {
      xllm::proto::ChatRequest req;
      if (xllm::decode_chat_request(std::move(processed), &req).ok())
        (void)req.ByteSizeLong();
    }
  } else if (ep == OpenAIEndpoint::COMPLETION) {
    (void)xllm::preprocess_completion_prompt(std::move(normalized));
  }
  return 0;
}
