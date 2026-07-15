# 大规模 KV 存储读写监控系统

基于 OpenTelemetry + Prometheus + Thanos + Grafana 的大规模分布式监控系统，用于监控 KV 存储服务的读写操作。

## 设计思路与优化

### 核心挑战

在大规模监控场景中（300 万指标序列、500 万 QPS），直接使用传统的 Prometheus 拉取模式面临以下问题：

| 问题 | 传统方案 | 后果 |
|------|---------|------|
| **高基数标签** | 每个实例有 unique instance.id | Prometheus 内存爆炸 |
| **数据重复** | 多实例上报相同序列 | 存储和计算冗余 |
| **Gateway 瓶颈** | 单 Gateway 无法处理 300 万序列 | 水平扩展困难 |

### 优化方案

#### 优化 1：去掉 instance 维度，使用固定 instance.id

**问题：** 传统做法是每个 SDK 实例使用唯一的 instance.id（如 IP+PID），导致相同 token+field 的数据在 Prometheus 中产生多个时间序列。

```cpp
// ❌ 传统做法：每个实例有不同的 instance.id
Resource::Create({
    {"service.name", "kv-simulator"},
    {"instance.id", "192.168.1.10:12345"}  // 每个实例不同
});

// 结果：token_1 + field_1 在 1000 个实例中产生 1000 个时间序列
// kv_read_total{token="token_1", field="field_1", instance_id="192.168.1.10:12345"} 12345
// kv_read_total{token="token_1", field="field_1", instance_id="192.168.1.11:12346"} 12346
// ... (1000 个序列)
```

**优化：** 所有实例使用**固定的 instance.id**

```cpp
// ✅ 优化做法：所有实例使用相同 instance.id
Resource::Create({
    {"service.name", "kv-simulator"},
    {"instance.id", "kv-simulator"}  // 固定值
});

// 结果：token_1 + field_1 只产生 1 个时间序列
// kv_read_total{token="token_1", field="field_1"} 12345678
```

**效果：**
- 序列数从 30 亿（300 万 × 1000 实例）降低到 **300 万**
- Prometheus 内存占用降低 1000 倍

#### 优化 2：Router 层一致性哈希

**问题：** 即使去掉了 instance 标签，Gateway 仍需处理 300 万序列，单实例无法承载。

**优化：** 在 Router 层使用 **streamID 一致性哈希**

```yaml
# router.yaml
exporters:
  load_balancing:
    routing_key: streamID  # 基于 streamID 哈希
    resolver:
      static:
        hostnames:
          - otel-gateway-1:4317
          - otel-gateway-2:4317
          # ... 更多 Gateway
```

**工作原理：**
```
streamID = hash(
    metric_name +           # "kv_read_total"
    attributes +            # {token: "token_1", field: "field_1"}
    resource_attributes +   # {service.name: "kv-simulator", instance.id: "kv-simulator"}
    scope_attributes        # {otel_scope_name: "kv-simulator", otel_scope_version: "1.0.0"}
)
```

- 相同 `token+field` → 相同 `streamID` → 路由到**同一 Gateway**
- Gateway 可正确累积来自 1000 个实例的增量

**效果：**
- 300 万序列均匀分片到 20 个 Gateway
- 每个 Gateway 只需处理 **15 万序列**

#### 优化 3：Delta 时间性 + Gateway 累加

**问题：** 如果 SDK 使用 Cumulative 模式，Gateway 故障重启后会丢失所有历史数据。

**优化：** SDK 使用 **Delta 模式**，Gateway 转为 Cumulative

```
SDK (Delta) → Router (哈希) → Gateway (累加多实例增量 → Cumulative) → Prometheus
```

**效果：**
- Gateway 故障重启只需重传 30 秒数据
- 网络传输效率高（传输增量而非累计值）

### 优化效果对比

| 指标 | 优化前 | 优化后 | 改善 |
|------|-------|-------|------|
| 序列数 | 30 亿 | 300 万 | **降低 1000 倍** |
| 单 Gateway 序列数 | 300 万 | 15 万 | **降低 20 倍** |
| Prometheus 内存 | ~300 GB | ~3 GB | **降低 100 倍** |
| 故障恢复数据量 | 全部历史 | 30 秒 | **大幅降低** |

## 原始需求与当前配置

### 原始生产环境规模（设计目标）

| 指标 | 生产环境规模 |
|------|-------------|
| Token 数量 | 3,000 |
| Field 数量 | 1,000 |
| **指标序列数** | **300 万** (3,000 × 1,000) |
| 目标 QPS | 500 万 |
| Gateway 实例 | 20+ |

### 当前本地运行配置

| 指标 | 本地配置 | 缩放比例 |
|------|---------|---------|
| Token 数量 | 100 | 1:30 |
| Field 数量 | 50 | 1:20 |
| **指标序列数** | **5,000** (100 × 50) | 1:600 |
| 目标 QPS | 500 | 1:10,000 |
| Gateway 实例 | 2 | 1:10 |

**说明：** 当前配置用于本地验证和开发，在生产环境中需要相应扩展配置以处理完整的 300 万指标序列规模。

## 生产环境流量与资源分析

### 生产环境配置

| 指标 | 数值 |
|------|------|
| **KV Simulator 实例数** | 1,000 个 |
| **每个实例 QPS** | 5,000 QPS |
| **总 QPS** | 500 万 QPS |
| **Token 数量** | 3,000 |
| **Field 数量** | 1,000 |
| **总序列数** | 300 万 (3,000 × 1,000) |
| **上报间隔** | 30 秒 (Delta 模式) |
| **Gateway 实例数** | 20 个 |

### 流量计算

#### 1. 单个 SDK 实例流量

| 指标 | 计算方式 | 数值 |
|------|---------|------|
| 每 30 秒处理操作数 | 5,000 QPS × 30 秒 | 150,000 次 |
| 每个 SDK 实例负责序列数 | 300 万 / 1,000 | 3,000 序列 |
| 每 30 秒上报频率 | 1 次 | 120 次/小时 |
| 每 30 秒上报数据量 | 3,000 序列的增量 | ~10-20 KB（OTLP 编码后） |

**关键点：** 由于 30 秒上报间隔，SDK 对 Router 的请求频率降低了 **30 倍**（从每秒请求变为每 30 秒一次）

#### 2. Router → Gateway 分片

| 指标 | 计算方式 | 数值 |
|------|---------|------|
| Router 收到总序列数 | 1,000 实例 × 3,000 序列/实例 | 300 万序列 |
| Gateway 分片数 | 300 万 / 20 Gateway | **15 万序列/Gateway** |
| 每个 Gateway 收到实例数 | 1,000 个实例（都上报到这 15 万序列） | 1,000 |
| 每个 Gateway 处理的 30 秒增量 | 1,000 实例 × 15 万序列 的增量总和 | 累加到 15 万序列 |

#### 3. 网络流量估算

| 路径 | 计算方式 | 估算值 |
|------|---------|--------|
| **SDK → Router** | 1,000 实例 × 20 KB/30秒 | ~670 KB/s |
| **Router → Gateway** | 300 万序列的聚合流量 | ~20-40 MB/s |
| **Gateway → Prometheus** | 15 万序列 × 15秒拉取 | ~5-10 MB/次 |

**注意：** Router → Gateway 的流量比 SDK → Router 大，因为 Router 收到的是 1,000 个实例的数据（虽然每个序列的增量值不大，但总量大）

### Gateway 内存占用估算

| 组件 | 计算方式 | 估算值 |
|------|---------|--------|
| 序列状态存储 | 15 万序列 × 200 字节 | ~30 MB |
| deltatocumulative 状态 | 15 万序列 × 16 字节（上次值） | ~2.4 MB |
| batch 处理缓冲 | 处理 1,000 实例的上报数据 | ~50-100 MB |
| OTLP 接收缓冲 | 临时接收缓冲 | ~50 MB |
| 其他处理器开销 | memory_limiter 等 | ~20-50 MB |
| **单 Gateway 总内存** | | **~150-250 MB** |

**扩容建议：**
- 为稳定性考虑，建议每个 Gateway 配置 **512MB - 1GB 内存**
- 20 个 Gateway 总内存需求：**10-20 GB**

### 与 Cumulative 模式对比

| 指标 | Delta 模式 | Cumulative 模式 |
|------|-----------|----------------- |
| 单次上报数据量 | 30 秒增量（固定大小） | 从启动开始的累计值（持续增长） |
| 数值大小 | 小（相对稳定） | 大（随时间增长） |
| 网络传输 | OTLP 编码效率高 | OTLP 编码后数据量大 |
| Gateway 故障恢复 | 只需重传 30 秒数据 | 需要重传全部累计值 |
| deltatocumulative 复杂度 | 低（累加增量） | 低（累加增量） |

### Prometheus 拉取

| 组件 | 频率 | 数据量 |
|------|------|--------|
| Prometheus Agent → Gateway | 15 秒一次 | 15 万序列，~5-10 MB/次 |

## 系统架构

### 架构图

```mermaid
flowchart TD
    subgraph INGESTION["📊 数据采集层 (水平扩展)"]
        KV["KV Simulator<br/>└─ OpenTelemetry C++ SDK<br/> ├─ Delta temporality<br/> ├─ 固定 instance.id<br/> └─ 30秒上报窗口"]
        
        ROUTER["Router (OTEL)<br/>└─ 一致性哈希<br/> └─ routing_key: streamID"]
        
        GW1["Gateway-1<br/>└─ deltatocumulative<br/> └─ Delta→Cumulative"]
        GW2["Gateway-2<br/>└─ deltatocumulative<br/> └─ Delta→Cumulative"]
        GWN["Gateway-N<br/>└─ deltatocumulative<br/> └─ Delta→Cumulative"]
        
        PROM1["Prometheus<br/>Agent-0"]
        PROM2["Prometheus<br/>Agent-1"]
        PROMN["Prometheus<br/>Agent-N"]
    end
    
    subgraph STORAGE["💾 存储层"]
        RECEIVE["Thanos Receive<br/>└─ hashring分片<br/> └─ metric hash"]
        
        R0["Receive-0<br/>replica:0"]
        R1["Receive-1<br/>replica:1"]
        RN["Receive-N<br/>replica:N"]
        
        MINIO["MinIO (S3)<br/>bucket: thanos<br/>└─ TSDB Blocks<br/> ├─ raw: 30天<br/> ├─ 5m: 2年<br/> └─ 1h: 5年"]
    end
    
    subgraph QUERY["🔍 查询层 (水平扩展)"]
        STORE["Thanos Store<br/>└─ 历史数据查询"]
        COMPACT["Thanos Compact<br/>└─ 降采样压缩"]
        QUERY_SERVER["Thanos Query<br/>└─ 合并查询<br/> └─ 实时+历史"]
        GRAFANA["Grafana<br/>└─ 可视化仪表板"]
    end
    
    KV -->|"OTLP HTTP<br/>Delta (30s)"| ROUTER
    ROUTER -.->|"streamID哈希<br/>token+field→同一Gateway"| GW1
    ROUTER -.->|"streamID哈希<br/>token+field→同一Gateway"| GW2
    ROUTER -.->|"streamID哈希<br/>token+field→同一Gateway"| GWN
    
    GW1 -->|"Scrape<br/>Cumulative"| PROM1
    GW2 -->|"Scrape<br/>Cumulative"| PROM2
    GWN -->|"Scrape<br/>Cumulative"| PROMN
    
    PROM1 -->|"Remote Write"| RECEIVE
    PROM2 -->|"Remote Write"| RECEIVE
    PROMN -->|"Remote Write"| RECEIVE
    
    RECEIVE -->|"hashring<br/>分片"| R0
    RECEIVE -->|"hashring<br/>分片"| R1
    RECEIVE -->|"hashring<br/>分片"| RN
    
    R0 -->|"写入"| MINIO
    R1 -->|"写入"| MINIO
    RN -->|"写入"| MINIO
    
    MINIO -.->|"读取"| STORE
    MINIO -.->|"读取"| COMPACT
    
    R0 -.->|"实时数据"| QUERY_SERVER
    R1 -.->|"实时数据"| QUERY_SERVER
    RN -.->|"实时数据"| QUERY_SERVER
    STORE -->|"历史数据"| QUERY_SERVER
    
    QUERY_SERVER -->|"HTTP API"| GRAFANA
    
    style KV fill:#e1f5ff
    style ROUTER fill:#fff4e6
    style GW1 fill:#e8f5e9
    style GW2 fill:#e8f5e9
    style GWN fill:#e8f5e9
    style RECEIVE fill:#f3e5f5
    style MINIO fill:#fce4ec
    style QUERY_SERVER fill:#fff9c4
    style GRAFANA fill:#e0f2f1
```

### 关键技术点说明

#### 1. Delta 时间性架构

| 组件 | 时间性 | 说明 |
|------|--------|------|
| **KV Simulator SDK** | Delta | 每 30 秒上报增量值（而非累计值） |
| **Gateway** | Delta→Cumulative | 将 Delta 转为 Cumulative 供 Prometheus 使用 |
| **Prometheus** | Cumulative | 期望接收累积模式的数据 |

**优势：**
- 减少网络传输量（只传输增量）
- Gateway 故障重启时数据丢失少（只需重传增量）

#### 2. 固定 instance.id 策略

```cpp
// 所有实例使用相同的 instance.id
Resource::Create({
    {"service.name", "kv-simulator"},
    {"instance.id", "kv-simulator"}  // 固定值
});
```

**目的：** 确保 Router 的一致性哈希正确工作
- 相同 `token+field` 的数据产生相同的 `streamID`
- Router 将相同 `streamID` 的数据路由到同一 Gateway
- Gateway 可以正确累积多个实例的增量

#### 3. 一致性哈希

| 位置 | 算法 | 用途 |
|------|------|------|
| **Router → Gateway** | xxhash (streamID) | 根据 `streamID = hash(attributes + resource + scope + metric)` 计算哈希 |
| **Thanos Receive** | metric hash | 根据 metric 名称+标签计算哈希，分配到不同 Receive 副本 |

#### 4. 分片策略

| 分片类型 | 位置 | 粒度 |
|---------|------|------|
| **streamID 分片** | Gateway | 基于 OpenTelemetry stream ID |
| **hashring 分片** | Thanos Receive | 基于 metric hash |
| **时间分片** | TSDB Block | 2 小时一块，支持降采样 |

#### 5. 数据流转

```
KV Simulator (多实例)
  ↓ Delta (30秒窗口)
Router (streamID 哈希)
  ↓ 相同 token+field → 同一 Gateway
Gateway (deltatocumulative)
  ↓ Cumulative (累加多实例增量)
Prometheus Agent
  ↓ Remote Write
Thanos Receive (hashring 分片)
  ↓
MinIO (对象存储)
```

## 快速开始

### 前置要求
- Docker 20.10+
- Docker Compose v2.0+
- 最少 8GB RAM

### 启动步骤

```bash
# 1. 创建环境变量配置文件
cp .env.example .env

# 2. （可选）编辑配置
# vim .env

# 3. 构建并启动所有服务
docker compose up -d --build

# 4. 查看状态
docker compose ps

# 5. 查看日志
docker compose logs -f
```

### 访问地址

| 服务 | 地址 | 凭据 |
|------|------|------|
| Grafana | http://localhost:3000 | admin / admin |
| Thanos Query | http://localhost:9090 | - |
| MinIO Console | http://localhost:9001 | minioadmin / minioadmin |

## 配置说明

编辑 `.env` 文件调整配置：

```bash
# KV 模拟器配置
TOKEN_COUNT=100          # Token 数量
FIELD_COUNT=50            # Field 数量  
KV_SIMULATOR_QPS=500      # 每个实例的 QPS
```

## 验证数据分片

检查 Gateway 数据分布：

```bash
# Gateway-1 序列数
curl -s http://localhost:18889/metrics | grep "^kv_read_total" | wc -l

# Gateway-2 序列数  
curl -s http://localhost:28889/metrics | grep "^kv_read_total" | wc -l

# 总序列数应为 5000 (100 tokens × 50 fields)
```

检查是否有重叠（应该无重叠）：

```bash
# 检查 token_1 的 field_0 是否只在一个 Gateway
echo "Gateway-1:" && curl -s http://localhost:18889/metrics | grep 'token="token_1".*field="field_0"'
echo "Gateway-2:" && curl -s http://localhost:28889/metrics | grep 'token="token_1".*field="field_0"'
```

## 数据保留策略

| 数据类型 | 保留时间 |
|---------|---------|
| 原始数据 | 30 天 |
| 5 分钟降采样 | 2 年 |
| 1 小时降采样 | 5 年 |

## 故障排查

### 服务无法启动
```bash
# 检查端口占用
netstat -tlnp | grep -E '3000|9000|9001|9090'

# 查看服务日志
docker compose logs <service-name>
```

### 数据分片不正确
```bash
# 检查 Router 日志
docker compose logs router | grep -i "routing\|backend"

# 检查 Gateway 日志
docker compose logs otel-gateway-1 | grep -i "deltatocumulative"
```

## 系统限制

| 指标 | 当前配置 | 最大支持 |
|-----|---------|---------|
| Token 数量 | 100 | 可扩展 |
| Field 数量 | 50 | 可扩展 |
| 指标序列数 | 5,000 (100×50) | 取决于内存 |
| QPS | 500 | 取决于 Gateway 实例数 |

## 许可证

MIT License
