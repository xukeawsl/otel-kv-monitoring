// 流量生成器实现
// 作用：生成可配置的KV读写流量，每30秒调用Counter->Add上报Delta值

#include "traffic_generator.h"
#include "metrics_collector.h"
#include <chrono>
#include <iostream>
#include <iomanip>

namespace kv_simulator {

TrafficGenerator::TrafficGenerator(MetricsCollector* metrics_collector,
                                  int token_count,
                                  int field_count,
                                  int qps)
    : metrics_collector_(metrics_collector),
      token_count_(token_count),
      field_count_(field_count),
      qps_(qps),
      running_(false),
      pattern_(TrafficPattern::UNIFORM),
      rng_(std::random_device{}()),
      token_dist_(0, token_count - 1),
      field_dist_(0, field_count - 1),
      hotspot_dist_(0, (token_count / 5) - 1),  // 20% hotspot
      hotspot_prob_(0.8),  // 80%概率访问hotspot
      total_operations_(0),
      read_operations_(0),
      write_operations_(0),
      last_log_time_(0) {

    InitTokensAndFields();
    std::cout << "✓ TrafficGenerator初始化完成" << std::endl;
}

TrafficGenerator::~TrafficGenerator() {
    Stop();
}

void TrafficGenerator::InitTokensAndFields() {
    // 生成Token列表
    for (int i = 0; i < token_count_; ++i) {
        tokens_.push_back("token_" + std::to_string(i));
    }
    
    // 生成Field列表
    for (int i = 0; i < field_count_; ++i) {
        fields_.push_back("field_" + std::to_string(i));
    }
    
    // 生成热点Token列表（前20%）
    int hotspot_count = token_count_ / 5;
    for (int i = 0; i < hotspot_count; ++i) {
        hotspot_tokens_.push_back(tokens_[i]);
    }
    
    std::cout << "✓ Token和Field列表生成完成 ("
              << token_count_ << " tokens, "
              << field_count_ << " fields)" << std::endl;
}

void TrafficGenerator::Start() {
    if (running_) {
        std::cout << "⚠ TrafficGenerator已在运行" << std::endl;
        return;
    }
    
    running_ = true;
    worker_thread_ = std::thread(&TrafficGenerator::WorkerLoop, this);
    std::cout << "✓ TrafficGenerator已启动" << std::endl;
}

void TrafficGenerator::Stop() {
    if (!running_) {
        return;
    }
    
    running_ = false;
    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }
    std::cout << "✓ TrafficGenerator已停止" << std::endl;
}

void TrafficGenerator::SetPattern(TrafficPattern pattern) {
    pattern_ = pattern;
    std::cout << "✓ 流量模式已设置为: " << static_cast<int>(pattern) << std::endl;
}

int TrafficGenerator::GetCurrentQPS() const {
    return qps_;
}

void TrafficGenerator::WorkerLoop() {
    std::cout << "✓ 工作线程已启动" << std::endl;

    // 计算每个请求的间隔时间（微秒）
    double interval_us = 1000000.0 / qps_;

    // 记录开始时间
    auto start_timestamp = std::chrono::steady_clock::now();
    last_log_time_.store(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());

    while (running_) {
        auto loop_start = std::chrono::steady_clock::now();

        // 根据当前流量模式生成请求
        switch (pattern_.load()) {
            case TrafficPattern::UNIFORM:
                GenerateUniformRequest();
                break;
            case TrafficPattern::HOTSPOT:
                GenerateHotspotRequest();
                break;
            case TrafficPattern::BURST:
                GenerateBurstRequest();
                break;
            case TrafficPattern::ZERO_TRAFFIC:
                GenerateZeroTraffic();
                break;
        }

        // 增加总操作计数
        total_operations_++;

        // 计算实际耗时
        auto loop_end = std::chrono::steady_clock::now();
        auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
            loop_end - loop_start
        ).count();

        // 每 10 秒输出一次统计信息
        auto current_time = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        if (current_time - last_log_time_.load() >= 10) {
            auto elapsed_sec = current_time - last_log_time_.load();
            uint64_t total = total_operations_.load();
            uint64_t reads = read_operations_.load();
            uint64_t writes = write_operations_.load();

            std::cout << "[QPS统计] " << elapsed_sec << "秒内操作数: "
                      << total << " (读: " << reads << ", 写: " << writes << ")"
                      << ", 实际QPS: " << (total / elapsed_sec) << std::endl;

            // 重置计数器
            total_operations_.store(0);
            read_operations_.store(0);
            write_operations_.store(0);
            last_log_time_.store(current_time);
        }

        // 等待剩余时间
        if (elapsed_us < interval_us) {
            int sleep_us = static_cast<int>(interval_us - elapsed_us);
            std::this_thread::sleep_for(std::chrono::microseconds(sleep_us));
        }
    }
}

void TrafficGenerator::GenerateUniformRequest() {
    // 随机选择Token和Field
    int token_idx = token_dist_(rng_);
    int field_idx = field_dist_(rng_);

    const std::string& token = tokens_[token_idx];
    const std::string& field = fields_[field_idx];

    // 80%读，20%写
    if (rng_() % 100 < 80) {
        metrics_collector_->RecordRead(token, field, 1);
        read_operations_++;
    } else {
        metrics_collector_->RecordWrite(token, field, 1);
        write_operations_++;
    }
}

void TrafficGenerator::GenerateHotspotRequest() {
    // 80%概率访问hotspot token
    const std::string* token;
    if (hotspot_prob_(rng_)) {
        int hotspot_idx = hotspot_dist_(rng_);
        token = &hotspot_tokens_[hotspot_idx];
    } else {
        int token_idx = hotspot_dist_(rng_) + (token_count_ / 5);
        if (token_idx >= token_count_) {
            token_idx = token_count_ - 1;
        }
        token = &tokens_[token_idx];
    }
    
    int field_idx = field_dist_(rng_);
    const std::string& field = fields_[field_idx];
    
    // 80%读，20%写
    if (rng_() % 100 < 80) {
        metrics_collector_->RecordRead(*token, field, 1);
    } else {
        metrics_collector_->RecordWrite(*token, field, 1);
    }
}

void TrafficGenerator::GenerateBurstRequest() {
    // 突发流量：10倍基线流量
    // 通过在一次循环中生成多个请求实现
    int burst_multiplier = 10;
    
    for (int i = 0; i < burst_multiplier; ++i) {
        int token_idx = token_dist_(rng_);
        int field_idx = field_dist_(rng_);
        
        const std::string& token = tokens_[token_idx];
        const std::string& field = fields_[field_idx];
        
        // 80%读，20%写
        if (rng_() % 100 < 80) {
            metrics_collector_->RecordRead(token, field, 1);
        } else {
            metrics_collector_->RecordWrite(token, field, 1);
        }
    }
}

void TrafficGenerator::GenerateZeroTraffic() {
    // 零流量模式：不生成任何请求
    // 只是等待，不上报指标
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

} // namespace kv_simulator
