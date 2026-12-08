// Fuzzes xllm's multipart/form-data parser, which reads the raw upload body of
// the speech-to-text (/v1/audio/transcriptions) and image endpoints, the same
// way speech_to_text_service_impl.cpp calls it.
//
// Input layout: byte 0 = options, then the client's Content-Type header value
// up to the first '\n', then the request body.
//   bits 0-2: body chunk size (0 = one block, else 1 << bit value bytes per
//             block), so the parser's random-access view walks a multi-block
//             IOBuf chain like a body that arrived in several reads;
//   bit 3:    small per-part limit (64 bytes) instead of 1 MiB.
#include <butil/iobuf.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#include "api_service/multipart_form_data.h"

namespace {
void free_block(void* p) { std::free(p); }
}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return -1;
  const uint8_t opts = data[0];
  const char* rest = reinterpret_cast<const char*>(data) + 1;
  const size_t rest_len = size - 1;
  const char* nl = static_cast<const char*>(std::memchr(rest, '\n', rest_len));
  if (nl == nullptr) return -1;
  const std::string content_type(rest, nl - rest);
  const char* body = nl + 1;
  const size_t body_len = rest_len - (nl - rest) - 1;

  butil::IOBuf buf;
  const unsigned chunk_bits = opts & 7;
  if (chunk_bits == 0) {
    buf.append(body, body_len);
  } else {
    const size_t chunk = size_t{1} << chunk_bits;
    for (size_t off = 0; off < body_len; off += chunk) {
      const size_t n = body_len - off < chunk ? body_len - off : chunk;
      void* block = std::malloc(n);
      std::memcpy(block, body + off, n);
      buf.append_user_data(block, n, free_block);
    }
  }
  const size_t max_part_bytes = (opts & 8) ? 64 : (size_t{1} << 20);

  xllm::api_service::MultipartFormData form;
  const xllm::Status status = xllm::api_service::parse_multipart_form_data(
      content_type, buf, max_part_bytes, form);
  if (!status.ok()) return 0;
  for (const char* field : {"model", "file", "language", "prompt"}) {
    (void)xllm::api_service::find_multipart_field_value(form, field);
  }
  for (const auto& part : form.parts) {
    (void)part.value.to_string();
  }
  return 0;
}
