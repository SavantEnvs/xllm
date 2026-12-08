// Fuzzes xllm's JsonReader, which reads model config.json /
// tokenizer_config.json / generation_config.json: parse_text on the input,
// then the dotted-key lookups the model loaders perform.
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <vector>

#include "core/util/json_reader.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  std::string text(reinterpret_cast<const char*>(data), size);
  xllm::JsonReader reader;
  try {
    if (!reader.parse_text(text)) return 0;
  } catch (const std::exception&) {
    return 0;
  }
  static const char* const kKeys[] = {
      "model_type",        "eos_token_id",        "vision_config.hidden_size",
      "text_config.rope_scaling.type", "architectures", "torch_dtype",
      "bos_token",         "chat_template",       "max_position_embeddings",
      "a.b.c",             "",                    "."};
  for (const char* key : kKeys) {
    try {
      (void)reader.contains(key);
      (void)reader.value_or<int64_t>(key, 0);
      (void)reader.value_or<std::string>(key, std::string());
      (void)reader.value_or<bool>(key, false);
      (void)reader.value_or<double>(key, 0.0);
      (void)reader.value_or<std::vector<int64_t>>(key, std::vector<int64_t>{});
      (void)reader.value_or<std::vector<std::string>>(
          std::vector<std::string>{key, "eos_token_id"}, std::vector<std::string>{});
    } catch (const std::exception&) {
      // value<T>() surfaces nlohmann type_error for mistyped config values.
    }
  }
  return 0;
}
