# CAN-Gateway：Linux SocketCAN 车载协议转换与监控网关

基于 **C++17 + Linux SocketCAN + POSIX Socket + CMake** 实现的轻量级车载 CAN 网关原型。支持标准 `.dbc` 信号级解析与原地回写、配置化报文过滤/篡改、周期报文超时监控（看门狗）以及 CAN-以太网（UDP/TCP）双向协议桥接，并配套单元测试、高负载延迟压测与 Valgrind 内存检测脚本。

---

## 一、系统架构

```mermaid
flowchart LR
    V0["vcan0 虚拟总线"] --> SC_IN["SocketCan 接收<br/>(poll 100ms 超时)"]
    SC_IN --> FILTER["帧过滤<br/>(忽略 ERR/RTR, 兼容 11/29位 ID)"]
    FILTER --> WD["TimeoutMonitor 看门狗<br/>(steady_clock + fault.log)"]
    FILTER --> DBC["DbcDatabase 解析<br/>(Intel / Motorola 位级编解码)"]
    DBC --> RE["RuleEngine 规则引擎<br/>(DROP / SET / SCALE / CLAMP)"]
    RE -- 命中 DROP --> DROP["拦截丢弃"]
    RE -- 放行 / 改写后 --> SC_OUT["SocketCan 转发 (vcan1)"]
    RE -- 放行 / 改写后 --> ETH["EthBridge 以太网桥接<br/>(16B 二进制封包, UDP/TCP)"]
    ETH --> RX["eth_receiver 接收端<br/>(校验帧头 + DBC 还原打印)"]
```

---

## 二、核心功能

1. **SocketCAN 底层封装 (`socket_can`)**
   - 采用 RAII 管理 `PF_CAN` / `SOCK_RAW` 套接字，析构时自动关闭文件描述符。
   - 使用 `poll()` 实现超时等待，避免主循环阻塞导致超时监控失效，并支持 `Ctrl+C` (`SIGINT`) 优雅退出。
2. **DBC 协议解析与位级编解码 (`dbc_parser`)**
   - 解析 `.dbc` 文件中的 `BO_`（报文）和 `SG_`（信号）定义，使用哈希表按 CAN ID 快速查找。
   - 支持 **Intel 小端 (`@1`)** 和 **Motorola 大端 (`@0`)** 跨字节信号提取与原地回写（不破坏相邻信号位）。
   - 支持有符号补码扩展、线性换算（`raw * scale + offset`）及 `[min, max]` 限幅保护。
3. **可配置规则引擎 (`rule_engine`)**
   - 通过 `config/rules.conf` 配置规则，无需重新编译：
     - `DROP <CAN_ID>`：拦截并丢弃指定报文。
     - `MODIFY <CAN_ID> <信号名> <SET|SCALE|CLAMP> <数值>`：解包、改写并原地重编码后转发。
4. **周期报文超时监控 (`timeout_monitor`)**
   - 基于单调时钟 `std::chrono::steady_clock` 检测关键周期报文是否中断。
   - 通过状态位实现边沿触发防刷屏，仅在超时发生（`[FAULT]`）与通信恢复（`[RECOVERED]`）时写入 `fault.log`。
   - 参考 MISRA 静态检查规范进行结构化改造（单一出口、显式布尔比较、显式优先级括号等）。
5. **CAN-以太网协议桥接 (`eth_bridge` / `eth_receiver`)**
   - 通过 `config/bridge.conf` 支持 **UDP / TCP 零代码切换** 与 CAN ID 转发白名单。
   - 自定义 **16 字节定长紧凑二进制包**（`#pragma pack(1)` + `static_assert` 校验），TCP 端支持 `MSG_NOSIGNAL` 防断开崩溃及自动重连，接收端使用 `MSG_WAITALL` 处理定长拆包。

### 以太网封包格式（共 16 字节，网络大端字节序）

| 偏移 (Byte) | 长度 | 字段名 | 说明 |
| :---: | :---: | :--- | :--- |
| `0..1` | 2B | `magic` | 帧头校验魔数 `0xAA55` |
| `2..5` | 4B | `can_id` | CAN 标识符 |
| `6` | 1B | `dlc` | 有效载荷长度（0~8） |
| `7` | 1B | `reserved` | 预留字节 `0x00` |
| `8..15` | 8B | `data[8]` | CAN 原始数据载荷 |

---

## 三、目录结构

```text
.
├── CMakeLists.txt           # CMake 构建配置 (C++17, -Wall -Wextra)
├── config/
│   ├── vehicle.dbc          # 车辆 CAN 信号数据库（含 Intel/Motorola/有符号信号）
│   ├── rules.conf           # 报文拦截与信号篡改规则
│   ├── timeouts.conf        # 周期报文超时阈值配置
│   └── bridge.conf          # 以太网桥接协议、目标地址与转发白名单
├── include/                 # 模块头文件
├── src/                     # 核心模块实现与 eth_receiver 对端接收程序
├── tests/
│   └── test_gateway.cpp     # 基于 Unity 框架的单元测试
├── scripts/
│   ├── measure_latency.py   # 高精度探针延迟与丢帧统计脚本
│   └── run_stress_test.sh   # 5路混合流量压测 + Valgrind 内存检测脚本
└── third_party/unity/       # Unity 轻量级 C 单元测试框架
```

---

## 四、快速开始（Ubuntu）

### 1. 安装依赖
```bash
sudo apt update
sudo apt install -y build-essential cmake can-utils python3 valgrind
```

### 2. 创建虚拟 CAN 总线 (`vcan0` / `vcan1`)
```bash
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan && sudo ip link set up vcan0
sudo ip link add dev vcan1 type vcan && sudo ip link set up vcan1
```

### 3. 编译项目
```bash
mkdir -p build && cd build
cmake ..
make -j$(nproc)
```

### 4. 运行网关与以太网接收端
```bash
# 终端 1：启动以太网接收端（默认 UDP 9000，可改为 tcp）
cd build && ./eth_receiver udp 9000

# 终端 2：启动 CAN 网关
cd build && ./can_gateway

# 终端 3：向 vcan0 发送测试帧（示例：0x100 EngineData）
cansend vcan0 100#A00F640000000000
```

### 5. 运行单元测试与一键压测
```bash
# 运行单元测试
./build/test_gateway

# 运行 5 路混合流量压测 + Valgrind 内存体检（在项目根目录执行）
bash scripts/run_stress_test.sh
```

---

## 五、实测性能与质量报告

测试环境：Ubuntu 虚拟机，使用 `scripts/run_stress_test.sh` 启动 5 路 `cangen`（2ms 间隔：正常帧 + `0x300` DROP 帧 + `RTR` 远程帧 + 29 位扩展随机 DLC 帧）并发注入，Python 探针以 `time.monotonic_ns()` 统计端到端延迟。

| 测试项 | 实测结果 |
| :--- | :--- |
| 压测时长 | `3.20 s` |
| `vcan1` 累计转发总帧数 | `4575 帧`（含背景混合流量） |
| 探针发送 / 接收 | `500 / 500 帧` |
| 丢帧率 | **`0.00%`（0 帧丢失）** |
| `DROP(0x300)` 拦截泄漏数 | **`0 帧`** |
| 平均转发延迟 | **`0.082 ms`** |
| 最小 / P95 / 最大转发延迟 | **`0.022 ms` / `0.126 ms` / `0.461 ms`** |
| Valgrind 内存体检 | **`0 errors from 0 contexts`** |
