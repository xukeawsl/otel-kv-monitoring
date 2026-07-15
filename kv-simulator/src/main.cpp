// KV模拟器主程序
// 作用：初始化MetricsCollector和TrafficGenerator，处理信号优雅关闭
// 架构：Delta temporality (30秒窗口) → Router (streamID哈希) → Gateway (deltatocumulative) → Prometheus

#include <iostream>
#include <memory>
#include <signal.h>
#include <chrono>
#include <thread>

#include "metrics_collector.h"
#include "traffic_generator.h"

using namespace kv_simulator;

// 全局变量用于信号处理
std::unique_ptr<TrafficGenerator> traffic_generator;
std::unique_ptr<MetricsCollector> metrics_collector;
volatile bool shutdown_requested = false;

// 信号处理函数
void signal_handler(int signal) {
    std::cout << "\n接收到信号 " << signal << "，准备优雅关闭..." << std::endl;
    shutdown_requested = true;
}

int main(int argc, char** argv) {
    // 从环境变量读取配置
    const char* token_count_str = std::getenv("TOKEN_COUNT");
    const char* field_count_str = std::getenv("FIELD_COUNT");
    const char* qps_str = std::getenv("QPS");
    const char* router_endpoint = std::getenv("ROUTER_ENDPOINT");

    int token_count = token_count_str ? std::stoi(token_count_str) : 100;
    int field_count = field_count_str ? std::stoi(field_count_str) : 50;
    int qps = qps_str ? std::stoi(qps_str) : 500;
    // 默认使用 HTTP 端点：localhost:4318/v1/metrics
    std::string router_endpoint_str = router_endpoint ? router_endpoint : "localhost:4318/v1/metrics";

    std::cout << "========================================" << std::endl;
    std::cout << "KV模拟器启动（Delta模式）" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Token数量: " << token_count << std::endl;
    std::cout << "Field数量: " << field_count << std::endl;
    std::cout << "目标QPS: " << qps << std::endl;
    std::cout << "Router端点: " << router_endpoint_str << std::endl;
    std::cout << "Delta窗口: 30秒" << std::endl;
    std::cout << "========================================" << std::endl;

    try {
        // 1. 初始化MetricsCollector
        std::cout << "初始化MetricsCollector..." << std::endl;
        metrics_collector = std::make_unique<MetricsCollector>(router_endpoint_str);

        // 2. 初始化TrafficGenerator
        std::cout << "初始化TrafficGenerator..." << std::endl;
        traffic_generator = std::make_unique<TrafficGenerator>(
            metrics_collector.get(),
            token_count,
            field_count,
            qps
        );

        // 3. 启动TrafficGenerator
        std::cout << "启动TrafficGenerator..." << std::endl;
        traffic_generator->Start();

        std::cout << "✓ KV模拟器运行中，按Ctrl+C停止" << std::endl;

        // 4. 注册信号处理
        signal(SIGINT, signal_handler);
        signal(SIGTERM, signal_handler);

        // 5. 主循环 - 等待关闭信号
        while (!shutdown_requested) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        std::cout << "关闭信号接收" << std::endl;

        // 6. 清理资源
        if (traffic_generator) {
            traffic_generator->Stop();
        }

        traffic_generator.reset();
        metrics_collector.reset();
        std::cout << "✓ KV模拟器已优雅关闭" << std::endl;
        return 0;

    } catch (const std::exception& e) {
        std::cerr << "错误: " << e.what() << std::endl;
        return 1;
    }
}
