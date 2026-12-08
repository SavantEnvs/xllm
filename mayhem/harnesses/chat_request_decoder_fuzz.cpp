// Fuzzes xllm's /v1/chat/completions body decoder: the structural scan that
// carves out the google.protobuf.Struct members, the rapidjson -> Struct
// conversion, json2pb on the blanked body, and the fallback to protobuf's
// JSON parser. Byte 0 selects the request type (ChatRequest for the LLM
// endpoint, MMChatRequest for the VLM one); the rest is the HTTP body.
#include <cstddef>
#include <cstdint>
#include <string>

#include "api_service/chat_request_decoder.h"
#include "chat.pb.h"
#include "multimodal.pb.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return -1;
  std::string body(reinterpret_cast<const char*>(data) + 1, size - 1);
  if (data[0] & 1) {
    xllm::proto::MMChatRequest request;
    const xllm::Status status = xllm::decode_chat_request(std::move(body), &request);
    if (status.ok()) (void)request.ByteSizeLong();
  } else {
    xllm::proto::ChatRequest request;
    const xllm::Status status = xllm::decode_chat_request(std::move(body), &request);
    if (status.ok()) (void)request.ByteSizeLong();
  }
  return 0;
}
