// 流量生成器头文件
// 作用：定义TrafficGenerator类，生成可配置的KV读写流量

#pragma once

#include <memory>
#include <vector>
#include <string>
#include <thread>
#include <atomic>
#include <random>

namespace kv_simulator {

// 前向声明
class MetricsCollector;

// 流量模式枚举
enum class TrafficPattern {
    UNIFORM,      // 均匀分布（所有token和field均匀分配）
    HOTSPOT,      // 热点分布（20% token承载80%流量）
    BURST,        // 突发流量（10倍基线流量持续60秒）
    ZERO_TRAFFIC  // 零流量（停止上报，用于测试告警）
};

// 流量生成器类
class TrafficGenerator {
public:
    // 构造函数
    // @param metrics_collector: 指标采集器
    // @param token_count: Token数量
    // @param field_count: Field数量
    // @param qps: 目标QPS（读写总和）
    TrafficGenerator(MetricsCollector* metrics_collector,
                    int token_count,
                    int field_count,
                    int qps);

    // 析构函数
    ~TrafficGenerator();

    // 启动流量生成
    void Start();

    // 停止流量生成
    void Stop();

    // 设置流量模式
    void SetPattern(TrafficPattern pattern);

    // 获取当前QPS
    int GetCurrentQPS() const;

private:
    // 指标采集器
    MetricsCollector* metrics_collector_;

    // 配置参数
    int token_count_;
    int field_count_;
    int qps_;

    // Token和Field列表
    std::vector<std::string> tokens_;
    std::vector<std::string> fields_;

    // 热点Token列表（20%）
    std::vector<std::string> hotspot_tokens_;

    // 工作线程
    std::thread worker_thread_;
    std::atomic<bool> running_;

    // 当前流量模式
    std::atomic<TrafficPattern> pattern_;

    // 随机数生成器
    std::mt19937 rng_;
    std::uniform_int_distribution<int> token_dist_;
    std::uniform_int_distribution<int> field_dist_;
    std::uniform_int_distribution<int> hotspot_dist_;
    std::bernoulli_distribution hotspot_prob_;

    // 调试计数器（用于验证实际QPS）
    std::atomic<uint64_t> total_operations_;
    std::atomic<uint64_t> read_operations_;
    std::atomic<uint64_t> write_operations_;
    std::atomic<uint64_t> last_log_time_;

    // 初始化Token和Field列表
    void InitTokensAndFields();

    // 生成单个请求（读或写）
    void GenerateRequest();

    // 工作线程函数
    void WorkerLoop();

    // 均匀分布生成请求
    void GenerateUniformRequest();

    // 热点分布生成请求
    void GenerateHotspotRequest();

    // 突发流量生成请求
    void GenerateBurstRequest();

    // 零流量（停止上报）
    void GenerateZeroTraffic();
};

} // namespace kv_simulator
