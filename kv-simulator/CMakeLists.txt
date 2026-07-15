cmake_minimum_required(VERSION 3.17)
project(kv-simulator VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 设置第三方库根目录（可通过外部参数覆盖）
set(THIRD_PARTY_ROOT "/usr/local/3rd" CACHE PATH "Root directory for third-party libs")

# 查找 OpenTelemetry
list(APPEND CMAKE_PREFIX_PATH "${THIRD_PARTY_ROOT}/opentelemetry-cpp/install")
find_package(opentelemetry-cpp REQUIRED COMPONENTS otlp_http_metric)

# 查找 Protobuf（opentelemetry-cpp 依赖）
# 优先使用 CMake，否则回退到 pkg-config
find_package(protobuf QUIET)
if(NOT protobuf_FOUND)
    include(FindPkgConfig)
    # 设置 pkg-config 搜索路径
    set(ENV{PKG_CONFIG_PATH} "${THIRD_PARTY_ROOT}/protobuf-3.19.4/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    pkg_check_modules(PROTOBUF REQUIRED protobuf IMPORTED_TARGET)
    # 为 opentelemetry-cpp 创建 protobuf::libprotobuf 别名
    if(NOT TARGET protobuf::libprotobuf AND TARGET PkgConfig::PROTOBUF)
        add_library(protobuf::libprotobuf ALIAS PkgConfig::PROTOBUF)
    endif()
endif()

# 查找系统依赖
find_package(Threads REQUIRED)
find_package(CURL REQUIRED)

add_executable(kv-simulator
    src/main.cpp
    src/metrics_collector.cpp
    src/traffic_generator.cpp
)

target_link_libraries(kv-simulator
    PRIVATE
    Threads::Threads
    opentelemetry-cpp::metrics
    opentelemetry-cpp::otlp_http_metric_exporter
    CURL::libcurl
    dl
)
