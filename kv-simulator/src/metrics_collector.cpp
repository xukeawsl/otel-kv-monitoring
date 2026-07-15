// 指标采集器实现
// 作用：使用OpenTelemetry C++ SDK采集KV服务指标并上报到Router（使用OTLP HTTP）
// 架构：Delta temporality (30秒窗口) → Router (streamID哈希) → Gateway (deltatocumulative) → Prometheus

#include "metrics_collector.h"
#include <opentelemetry/exporters/otlp/otlp_http_metric_exporter.h>
#include <opentelemetry/exporters/otlp/otlp_http_metric_exporter_factory.h>
#include <opentelemetry/exporters/otlp/otlp_http_metric_exporter_options.h>
#include <opentelemetry/exporters/otlp/otlp_preferred_temporality.h>
#include <opentelemetry/sdk/metrics/meter_provider.h>
#include <opentelemetry/sdk/metrics/export/periodic_exporting_metric_reader_factory.h>
#include <opentelemetry/sdk/metrics/view/view_registry.h>
#include <opentelemetry/sdk/resource/resource.h>
#include <opentelemetry/common/key_value_iterable_view.h>
#include <iostream>
#include <array>

namespace kv_simulator {

using namespace opentelemetry::sdk::metrics;
using namespace opentelemetry::sdk::resource;
using namespace opentelemetry::exporter::otlp;

MetricsCollector::MetricsCollector(const std::string& endpoint) {
    InitMeterProvider(endpoint);
    CreateCounters();
    std::cout << "✓ MetricsCollector初始化完成" << std::endl;
}

MetricsCollector::~MetricsCollector() {
    Shutdown();
}

void MetricsCollector::Shutdown() {
    read_counter_.reset();
    write_counter_.reset();

    if (meter_provider_) {
        meter_provider_->ForceFlush();
        meter_provider_.reset();
    }

    reader_holder_.reset();
}

void MetricsCollector::InitMeterProvider(const std::string& endpoint) {
    // 配置 OTLP HTTP Exporter
    OtlpHttpMetricExporterOptions options;

    std::string http_endpoint = endpoint;
    if (http_endpoint.find("http://") != 0 && http_endpoint.find("https://") != 0) {
        http_endpoint = "http://" + http_endpoint;
    }
    if (http_endpoint.find("/v1/metrics") == std::string::npos) {
        http_endpoint += "/v1/metrics";
    }

    options.url = http_endpoint;
    options.console_debug = true;
    // Delta 模式：上报增量而非累计值
    options.aggregation_temporality = PreferredAggregationTemporality::kDelta;

    std::cout << "OTLP HTTP endpoint: " << options.url << std::endl;

    // 创建 Exporter 和 Reader
    auto exporter = OtlpHttpMetricExporterFactory::Create(options);

    PeriodicExportingMetricReaderOptions reader_options;
    reader_options.export_interval_millis = std::chrono::milliseconds(30000);
    reader_options.export_timeout_millis = std::chrono::milliseconds(5000);

    auto reader = PeriodicExportingMetricReaderFactory::Create(std::move(exporter), reader_options);

    // 创建 Resource（固定 instance.id 确保 streamID 一致性）
    auto resource = Resource::Create({
        {"service.name", "kv-simulator"},
        {"instance.id", "kv-simulator"}
    });

    // 创建 MeterProvider
    auto views = std::unique_ptr<ViewRegistry>(new ViewRegistry());
    meter_provider_ = std::shared_ptr<MeterProvider>(new MeterProvider(std::move(views), resource));

    // 添加 MetricReader
    auto *reader_raw = reader.get();
    std::shared_ptr<MetricReader> reader_shared(reader_raw, [](MetricReader*) {});
    meter_provider_->AddMetricReader(reader_shared);
    reader_holder_ = std::move(reader);

    // 获取 Meter
    meter_ = meter_provider_->GetMeter("kv-simulator", "1.0.0");

    std::cout << "✓ MeterProvider初始化完成 (Delta窗口: 30秒)" << std::endl;
}

void MetricsCollector::CreateCounters() {
    read_counter_ = meter_->CreateUInt64Counter(
        "kv_read_total",
        "KV读操作计数 (Delta)",
        "1"
    );

    write_counter_ = meter_->CreateUInt64Counter(
        "kv_write_total",
        "KV写操作计数 (Delta)",
        "1"
    );

    std::cout << "✓ Counter指标创建完成 (kv_read_total, kv_write_total, Delta模式)" << std::endl;
}

void MetricsCollector::RecordRead(const std::string& token, const std::string& field, uint64_t count) {
    std::array<std::pair<opentelemetry::nostd::string_view, opentelemetry::common::AttributeValue>, 2> attrs = {{
        {opentelemetry::nostd::string_view("token"), opentelemetry::nostd::string_view(token)},
        {opentelemetry::nostd::string_view("field"), opentelemetry::nostd::string_view(field)}
    }};
    auto attributes = opentelemetry::common::MakeKeyValueIterableView(attrs);
    read_counter_->Add(count, attributes);
}

void MetricsCollector::RecordWrite(const std::string& token, const std::string& field, uint64_t count) {
    std::array<std::pair<opentelemetry::nostd::string_view, opentelemetry::common::AttributeValue>, 2> attrs = {{
        {opentelemetry::nostd::string_view("token"), opentelemetry::nostd::string_view(token)},
        {opentelemetry::nostd::string_view("field"), opentelemetry::nostd::string_view(field)}
    }};
    auto attributes = opentelemetry::common::MakeKeyValueIterableView(attrs);
    write_counter_->Add(count, attributes);
}

} // namespace kv_simulator
