#!/usr/bin/env bash
#
# mayhem/build.sh — build xLLM's fuzz harnesses and its torch-free functional tests.
#
# xLLM's CMake build requires libtorch, Rust, folly and gitcode-hosted submodules, none of
# which the parsing code fuzzed here uses. brpc (butil::IOBuf, json2pb, bundled rapidjson), which
# the multipart and chat-body decoders do use, is prebuilt from apache/brpc by the Dockerfile
# under /opt/toolchains/deps/brpc-<version>/ (uninstrumented, like the apt libraries). This script compiles exactly the upstream source
# subsets the targets reach (the same SRCS as the upstream cc_library() rules for
# function_call, parser, partial_json_parser and the api_service JSON preprocessors and OpenAI
# request normalizer), with
# protoc-generated messages, against debian's glog/protobuf/nlohmann-json/gtest and the abseil
# built under /opt/toolchains/deps/ (debian's has a non-std absl::string_view).
#   fuzz build: $SANITIZER_FLAGS $DEBUG_FLAGS        -> mayhem/build/fuzz/
#   (+ core/framework/tokenizer/rwkv_tokenizer.cpp, for its upstream gtest suite)
#   test build: normal flags (+ $COVERAGE_FLAGS)     -> mayhem/build/test/
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${BRPC_DIR:=$(ls -d /opt/toolchains/deps/brpc-* | sort -V | tail -1)}"
: "${ABSL_DIR:=$(ls -d /opt/toolchains/deps/abseil-cpp-* | sort -V | tail -1)}"
export PKG_CONFIG_PATH="$ABSL_DIR/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
OUT="$SRC/mayhem/build"
PB="$OUT/pb"
mkdir -p "$PB" "$OUT/fuzz" "$OUT/test"

# 1) protobuf messages used by core/common/types.h and the api_service parsers.
protoc --proto_path=xllm/proto --cpp_out="$PB" \
  xllm/proto/common.proto xllm/proto/chat.proto xllm/proto/completion.proto \
  xllm/proto/anthropic.proto xllm/proto/multimodal.proto xllm/proto/tensor.proto \
  xllm/proto/embedding.proto

LIB_SRCS=(
  xllm/function_call/base_format_detector.cpp
  xllm/function_call/qwen25_detector.cpp
  xllm/function_call/qwen3_coder_detector.cpp
  xllm/function_call/kimik2_detector.cpp
  xllm/function_call/deepseekv3_detector.cpp
  xllm/function_call/deepseekv32_detector.cpp
  xllm/function_call/glm45_detector.cpp
  xllm/function_call/glm47_detector.cpp
  xllm/function_call/function_call_parser.cpp
  xllm/parser/detector_registry.cpp
  xllm/parser/reasoning_detector.cpp
  xllm/parser/reasoning_parser.cpp
  xllm/core/util/partial_json_parser.cpp
  xllm/core/util/partial_json_parser/parser.cpp
  xllm/core/util/uuid.cpp
  xllm/core/util/json_reader.cpp
  xllm/core/framework/tokenizer/rwkv_tokenizer.cpp
  xllm/api_service/json_scan.cpp
  xllm/api_service/json_fast_path.cpp
  xllm/api_service/chat_json_parser.cpp
  xllm/api_service/completion_json_parser.cpp
  xllm/api_service/chat_struct_spans.cpp
  xllm/api_service/chat_request_decoder.cpp
  xllm/api_service/multipart_form_data.cpp
  xllm/api_service/openai_request.cpp
  xllm/api_service/tool_call_response.cpp
  xllm/api_service/stream_output_parser.cpp
  xllm/api_service/anthropic_stream_utils.cpp
  "$PB/common.pb.cc" "$PB/chat.pb.cc" "$PB/completion.pb.cc" "$PB/anthropic.pb.cc"
  "$PB/multimodal.pb.cc" "$PB/tensor.pb.cc" "$PB/embedding.pb.cc"
)
INCS=(-I"$SRC/xllm" -I"$SRC/xllm/core" -I"$SRC" -I"$PB" -I"$SRC/xllm/function_call" -isystem "$ABSL_DIR/include" -isystem "$BRPC_DIR/include")
# shellcheck disable=SC2207
LIBS=("$BRPC_DIR/lib/libbrpc.a" $(pkg-config --libs protobuf absl_strings absl_str_format absl_random_random absl_hash absl_raw_hash_set libglog) -lgflags -lssl -lcrypto -lz -ldl -lpthread -lm)

# build_lib <objdir> <archive> <flags...>: compile LIB_SRCS in parallel and archive them.
build_lib() {
  local objdir="$1" archive="$2"; shift 2
  mkdir -p "$objdir"
  local objs=() pairs=() s o
  for s in "${LIB_SRCS[@]}"; do
    o="$objdir/$(echo "$s" | sed "s|^$PB/|pb/|; s|/|_|g").o"
    objs+=("$o")
    pairs+=("$s" "$o")
  done
  printf '%s\0' "${pairs[@]}" | \
    xargs -0 -n2 -P"$MAYHEM_JOBS" sh -c \
      'x=; case "$0" in *chat_request_decoder.cpp) x=$DECODER_FLAGS;; esac
       "$CXX" -std=c++20 $FLAGS $x $INCS_STR -c "$0" -o "$1"'
  rm -f "$archive"
  ar rcs "$archive" "${objs[@]}"
}

# 2) Sanitized, instrumented build of the project sources + harnesses.
# -DNDEBUG_SANITIZER: the deps/ abseil is built without sanitizers, so its swisstable has no
# "generations" (EmptyGeneration() returns nullptr); abseil's headers enable generations under
# ASan unless NDEBUG_SANITIZER is set, which makes every flat_hash_map access a null load
# (UBSan) from the ABI mismatch. The macro is abseil's own switch for exactly this.
FUZZ_FLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link -O1 -DNDEBUG_SANITIZER"
# -fno-sanitize=null,pointer-overflow on chat_request_decoder.cpp only: brpc's bundled rapidjson
# (an old copy, inlined into that file) has two null-pointer UBs that fire on every body with a
# Struct member, both fixed in later upstream rapidjson: Document::ParseStream binds
# `&stack_.GetAllocator()` through a null allocator_ (null), and Stack::Push computes
# `stackTop_ + n` on the still-null stack before its first Expand (pointer-overflow). Neither
# value is dereferenced. ASan still reports a real null dereference as a SEGV, and the rest of
# UBSan stays on for this file and everywhere else.
FLAGS="$FUZZ_FLAGS"; INCS_STR="${INCS[*]}"; DECODER_FLAGS="-fno-sanitize=null,pointer-overflow"
export FLAGS INCS_STR DECODER_FLAGS
build_lib "$OUT/fuzz/obj" "$OUT/fuzz/libxllm_fuzz.a"

$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/fuzz/standalone_main.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$OUT/fuzz/lsan_off.o"

for t in function_call_parser reasoning_parser partial_json_parser json_reader chat_json_parser \
  multipart_form_data chat_request_decoder openai_request; do
  $CXX -std=c++20 $FUZZ_FLAGS "${INCS[@]}" -c "$SRC/mayhem/harnesses/${t}_fuzz.cpp" -o "$OUT/fuzz/${t}_fuzz.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OUT/fuzz/${t}_fuzz.o" "$OUT/fuzz/lsan_off.o" \
    "$OUT/fuzz/libxllm_fuzz.a" "${LIBS[@]}" -o "$OUT/fuzz/${t}_fuzz"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$OUT/fuzz/${t}_fuzz.o" "$OUT/fuzz/standalone_main.o" "$OUT/fuzz/lsan_off.o" \
    "$OUT/fuzz/libxllm_fuzz.a" "${LIBS[@]}" -o "$OUT/fuzz/${t}_fuzz-standalone"
done

# 3) Upstream's own gtest suites for the same code, with normal flags.
FLAGS="-O1 $COVERAGE_FLAGS"; DECODER_FLAGS=; export FLAGS DECODER_FLAGS
build_lib "$OUT/test/obj" "$OUT/test/libxllm.a"
TESTS=(
  tests/function_call/qwen25_detector_test.cpp
  tests/function_call/qwen3_coder_detector_test.cpp
  tests/function_call/kimik2_detector_test.cpp
  tests/function_call/deepseekv3_detector_test.cpp
  tests/function_call/deepseekv32_detector_test.cpp
  tests/function_call/glm45_detector_test.cpp
  tests/function_call/glm47_detector_test.cpp
  tests/core/util/partial_json_parser/examples_test.cpp
  tests/core/util/partial_json_parser/loads_test.cpp
  tests/core/util/partial_json_parser/property_based_test.cpp
  tests/api_service/chat_json_parser_test.cpp
  tests/api_service/completion_json_parser_test.cpp
  tests/api_service/json_fast_path_test.cpp
  tests/api_service/chat_request_decoder_test.cpp
  tests/api_service/anthropic_protocol_test.cpp
  tests/api_service/anthropic_json_test.cpp
  tests/api_service/sampling_protocol_test.cpp
  tests/core/framework/tokenizer/rwkv_tokenizer_test.cpp
  tests/api_service/tool_call_response_test.cpp
  tests/api_service/anthropic_stream_utils_test.cpp
  tests/processors/vision_token_scanner_test.cpp
)
pids=()
for s in "${TESTS[@]}"; do
  $CXX -std=c++20 $FLAGS "${INCS[@]}" "$s" "$OUT/test/libxllm.a" "${LIBS[@]}" -lgtest_main -lgtest \
    -o "$OUT/test/$(basename "$s" .cpp)" &
  pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
ls -l "$OUT"/fuzz/*_fuzz "$OUT"/test/*_test
