#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace gw {

struct MonitorItem {
    uint32_t    can_id     = 0;
    std::string name;
    int64_t     timeout_ms = 2000;
    bool        is_timeout = false; // 防刷屏状态位
    std::chrono::steady_clock::time_point last_seen;
};

class TimeoutMonitor {
public:
    bool load_from_file(const std::string& config_path,
                        const std::string& log_path = "fault.log");

    // 收到指定 CAN ID 时调用：刷新时间；若之前已超时，记录恢复日志
    void feed(uint32_t can_id);

    // 主循环定期调用：检查是否有报文超过 timeout_ms 未到达
    void check_timeouts();

    std::size_t count() const { return monitors_.size(); }
bool is_timed_out(uint32_t can_id) const;
private:
    void write_log(const std::string& level, const std::string& message);

    std::unordered_map<uint32_t, MonitorItem> monitors_;
    std::string log_path_ = "fault.log";
};

} // namespace gw
