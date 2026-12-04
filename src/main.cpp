#include "dbc_parser.hpp"
#include "socket_can.hpp"
#include "rule_engine.hpp"
#include <csignal>
#include <iomanip>
#include <iostream>
#include "timeout_monitor.hpp"
#include "eth_bridge.hpp"
namespace {
volatile std::sig_atomic_t g_running = 1;
void on_signal(int) { g_running = 0; } // 捕获 Ctrl+C 优雅退出
}

int main() {
    std::signal(SIGINT, on_signal);

    gw::DbcDatabase dbc;
    if (!dbc.load_from_file("../config/vehicle.dbc")) return 1;
    gw::RuleEngine rules;
if (!rules.load_from_file("../config/rules.conf")) return 1;
std::cout << "[GW] 已加载 " << rules.rule_count() << " 条过滤/篡改规则\n";
    gw::TimeoutMonitor watchdog;
if (!watchdog.load_from_file("../config/timeouts.conf", "fault.log")) return 1;
std::cout << "[GW] 已启用 " << watchdog.count() << " 条周期报文超时监控\n";
    gw::EthBridge eth;
if (!eth.load_from_file("../config/bridge.conf")) return 1;

    gw::SocketCan can_in, can_out;
    if (!can_in.open("vcan0") || !can_out.open("vcan1")) return 1;

    std::cout << "[GW] 网关启动成功: vcan0 -> vcan1 (按 Ctrl+C 退出)\n";

    while (g_running) {
       watchdog.check_timeouts();
        struct can_frame frame {};
        int ret = can_in.read_frame(frame, 100); // 最多等 100ms
        if (ret <= 0) continue;                  // 0=超时，继续下一轮
        
        // 跳过错误帧/远程帧，提取纯 CAN ID
        if (frame.can_id & (CAN_ERR_FLAG | CAN_RTR_FLAG)) continue;
        uint32_t can_id = (frame.can_id & CAN_EFF_FLAG)
                              ? (frame.can_id & CAN_EFF_MASK)
                              : (frame.can_id & CAN_SFF_MASK);
        watchdog.feed(can_id);
        // 查 DBC 实时解包打印
        if (const auto* msg = dbc.find_message(can_id)) {
            std::cout << "[RX] 0x" << std::hex << std::uppercase << can_id << std::dec
                      << " (" << msg->name << "): ";
            for (const auto& sig : msg->signals) {
                std::cout << sig.name << "=" << std::fixed << std::setprecision(2)
                          << sig.decode(frame.data) << sig.unit << "  ";
            }
            std::cout << "\n";
        } else {
            std::cout << "[RX] 0x" << std::hex << can_id << std::dec << " (未知ID，直接透传)\n";
        }
        if (!rules.process(can_id, frame.data, dbc)) {
    continue; // 命中 DROP，直接丢弃，不转发到 vcan1！
}

        can_out.write_frame(frame);
        eth.send_can_frame(can_id, frame.can_dlc, frame.data);

}
    

    std::cout << "[GW] 已安全退出。\n";
    return 0;
}
