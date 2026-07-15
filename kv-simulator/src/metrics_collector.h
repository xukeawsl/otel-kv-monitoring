// 指标采集器头文件
// 作用：定义MetricsCollector类，使用OpenTelemetry C++ SDK采集和上报KV服务指标
// 架构：Delta temporality (30秒窗口) → Router (streamID哈希) → Gateway (deltatocumulative) → Prometheus

#pragma once

#include <memory>
#include <string>
#include <opentelemetry/sdk/metrics/meter_provider.h>
#include <opentelemetry/sdk/metrics/metric_reader.h>
#include <opentelemetry/metrics/meter.h>
#include <opentelemetry/metrics/sync_instruments.h>

namespace kv_simulator {

class MetricsCollector {
public:
    explicit MetricsCollector(const std::string& endpoint);
    ~MetricsCollector();

    void Shutdown();

    void RecordRead(const std::string& token, const std::string& field, uint64_t count);
    void RecordWrite(const std::string& token, const std::string& field, uint64_t count);

private:
    std::shared_ptr<opentelemetry::sdk::metrics::MeterProvider> meter_provider_;
    opentelemetry::nostd::shared_ptr<opentelemetry::metrics::Meter> meter_;
    opentelemetry::nostd::unique_ptr<opentelemetry::metrics::Counter<uint64_t>> read_counter_;
    opentelemetry::nostd::unique_ptr<opentelemetry::metrics::Counter<uint64_t>> write_counter_;
    std::unique_ptr<opentelemetry::sdk::metrics::MetricReader> reader_holder_;

    void InitMeterProvider(const std::string& endpoint);
    void CreateCounters();
};

} // namespace kv_simulator
