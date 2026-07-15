# KV Simulator Dockerfile
# 使用 Ubuntu 22.04 作为基础镜像

FROM ubuntu:22.04 AS builder

# 避免交互式提示
ENV DEBIAN_FRONTEND=noninteractive
ENV THIRD_PARTY_ROOT=/usr/local/3rd

# 安装构建工具和依赖
RUN apt-get update && apt-get install -y \
    build-essential \
    cmake \
    git \
    libssl-dev \
    libcurl4-openssl-dev \
    autoconf \
    automake \
    libtool \
    && rm -rf /var/lib/apt/lists/*

# 源码编译 protobuf 3.19.4（使用 CMake 以支持 CMake 配置文件）
WORKDIR /tmp
RUN git clone --depth 1 --branch v3.19.4 https://github.com/protocolbuffers/protobuf.git && \
    cd protobuf/cmake && \
    mkdir build && cd build && \
    cmake -DCMAKE_BUILD_TYPE=Release \
          -DBUILD_SHARED_LIBS=ON \
          -Dprotobuf_BUILD_TESTS=OFF \
          -DCMAKE_INSTALL_PREFIX=${THIRD_PARTY_ROOT}/protobuf-3.19.4 \
          .. && \
    make -j$(nproc) && \
    make install

# 构建 OpenTelemetry C++ SDK v1.12.0
ENV PKG_CONFIG_PATH=${THIRD_PARTY_ROOT}/protobuf-3.19.4/lib/pkgconfig
ENV LD_LIBRARY_PATH=${THIRD_PARTY_ROOT}/protobuf-3.19.4/lib

RUN git clone --depth 1 --branch v1.12.0 https://github.com/open-telemetry/opentelemetry-cpp.git && \
    cd opentelemetry-cpp && \
    mkdir build && cd build && \
    cmake -DCMAKE_BUILD_TYPE=Release \
          -DWITH_OTLP_HTTP=ON \
          -DWITH_OTLP_GRPC=OFF \
          -DWITH_METRICS=ON \
          -DWITH_LOGS=OFF \
          -DWITH_TRACES=OFF \
          -DBUILD_TESTING=OFF \
          -DWITH_EXAMPLES=OFF \
          -DBUILD_SHARED_LIBS=ON \
          -DCMAKE_PREFIX_PATH=${THIRD_PARTY_ROOT}/protobuf-3.19.4 \
          -DCMAKE_INSTALL_PREFIX=${THIRD_PARTY_ROOT}/opentelemetry-cpp/install \
          .. && \
    make -j$(nproc) && \
    make install

# 构建 KV Simulator
WORKDIR /build
COPY CMakeLists.txt ./
COPY src/ ./src/

RUN cmake -B build \
      -DCMAKE_PREFIX_PATH="${THIRD_PARTY_ROOT}/opentelemetry-cpp/install;${THIRD_PARTY_ROOT}/protobuf-3.19.4" \
      -DTHIRD_PARTY_ROOT=${THIRD_PARTY_ROOT} && \
    cmake --build build --parallel

# 运行阶段
FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y \
    libssl3 \
    libcurl4 \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

COPY --from=builder /build/build/kv-simulator /usr/local/bin/kv-simulator
COPY --from=builder /usr/local/3rd /usr/local/3rd

ENV LD_LIBRARY_PATH=/usr/local/3rd/opentelemetry-cpp/install/lib:/usr/local/3rd/protobuf-3.19.4/lib
ENV TOKEN_COUNT=100
ENV FIELD_COUNT=50
ENV QPS=500
ENV ROUTER_ENDPOINT=http://router:4318/v1/metrics

CMD ["/usr/local/bin/kv-simulator"]
