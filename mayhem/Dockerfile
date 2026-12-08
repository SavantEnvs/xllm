# syntax=docker/dockerfile:1.7
#
# Commit image for xLLM. The full CMake build needs libtorch, Rust, folly and gitcode
# submodules; the fuzz targets and the functional suite only need the torch-free parsing
# sources (tool-call / reasoning detectors, request-body JSON preprocessing and decoding,
# multipart upload parsing, partial JSON, JsonReader). Those build against debian's glog /
# protobuf / nlohmann-json / gtest plus two dependencies cached under /opt/toolchains/deps/:
#   abseil-cpp: debian's libabsl is built with ABSL_OPTION_USE_STD_STRING_VIEW=0, so its
#               absl::string_view is not std::string_view and multipart_form_data.cpp does not
#               compile; upstream builds abseil from source with the stock options.
#   brpc:       butil::IOBuf, json2pb and the bundled rapidjson (upstream's third_party/brpc
#               submodule lives on gitcode; this is the apache/brpc release).
# Both are built uninstrumented, static, with -g -gdwarf-3, out of tree from their src/.
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
ARG SOURCE_DATE_EPOCH
ARG SANITIZER_FLAGS
ARG COVERAGE_FLAGS=
ARG MAYHEM_JOBS=

USER root
RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
    apt-get update && apt-get install -yq --no-install-recommends \
        pkg-config protobuf-compiler libprotobuf-dev libprotoc-dev libgoogle-glog-dev \
        libgflags-dev nlohmann-json3-dev libgtest-dev libleveldb-dev libssl-dev zlib1g-dev cmake \
 && rm -rf /var/lib/apt/lists/*

ARG ABSL_VERSION=20240722.0
ARG ABSL_SHA256=f50e5ac311a81382da7fa75b97310e4b9006474f9560ac46f54a9967f07d4ae3
RUN set -eux; d=/opt/toolchains/deps/abseil-cpp-${ABSL_VERSION}; mkdir -p "$d/src"; \
    curl -fsSL -o /tmp/absl.tgz https://github.com/abseil/abseil-cpp/archive/refs/tags/${ABSL_VERSION}.tar.gz; \
    echo "${ABSL_SHA256}  /tmp/absl.tgz" | sha256sum -c -; \
    tar xzf /tmp/absl.tgz -C "$d/src" --strip-components=1; rm /tmp/absl.tgz; \
    cmake -S "$d/src" -B /tmp/absl-build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$d" \
      -DCMAKE_CXX_STANDARD=20 -DABSL_PROPAGATE_CXX_STD=ON -DABSL_BUILD_TESTING=OFF -DBUILD_SHARED_LIBS=OFF \
      -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_INSTALL_LIBDIR=lib \
      -DCMAKE_C_FLAGS="-g -gdwarf-3" -DCMAKE_CXX_FLAGS="-g -gdwarf-3"; \
    cmake --build /tmp/absl-build -j"$(nproc)"; cmake --install /tmp/absl-build; rm -rf /tmp/absl-build; \
    chmod -R a+rX,a-w "$d"

ARG BRPC_VERSION=1.18.0
ARG BRPC_SHA256=763795b13309e353642105fe8b55583ebf5a19a0e3b398a5fb4f9268c728cafc
RUN set -eux; d=/opt/toolchains/deps/brpc-${BRPC_VERSION}; mkdir -p "$d/src" "$d/lib"; \
    curl -fsSL -o /tmp/brpc.tgz https://github.com/apache/brpc/archive/refs/tags/${BRPC_VERSION}.tar.gz; \
    echo "${BRPC_SHA256}  /tmp/brpc.tgz" | sha256sum -c -; \
    tar xzf /tmp/brpc.tgz -C "$d/src" --strip-components=1; rm /tmp/brpc.tgz; \
    cmake -S "$d/src" -B /tmp/brpc-build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DWITH_GLOG=ON \
      -DBUILD_BRPC_TOOLS=OFF -DBUILD_UNIT_TESTS=OFF -DDOWNLOAD_GTEST=OFF \
      -DCMAKE_C_FLAGS="-g -gdwarf-3" -DCMAKE_CXX_FLAGS="-g -gdwarf-3"; \
    cmake --build /tmp/brpc-build --target brpc-static -j"$(nproc)"; \
    cp /tmp/brpc-build/output/lib/libbrpc.a "$d/lib/"; cp -r /tmp/brpc-build/output/include "$d/include"; \
    rm -rf /tmp/brpc-build; chmod -R a+rX,a-w "$d"
USER mayhem

USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh — repo ships no functional tests"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
