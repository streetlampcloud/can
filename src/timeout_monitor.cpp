#include "timeout_monitor.hpp"

#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>

namespace gw {

namespace {

std::string current_time_str() {
    auto now      = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf {};
    (void)localtime_r(&t, &tm_buf);
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

// 按空白切分一行配置（替代 iss >>，避免 C 检查器把 >> 误判为右移位运算 10.1）
std::vector<std::string> split_whitespace(const std::string& line) {
    std::vector<std::string> tokens;
    std::size_t pos = 0U;
    while (pos < line.size()) {
        const std::size_t start = line.find_first_not_of(" \t\r\n", pos);
        if (start == std::string::npos) {
            pos = line.size();
        } else {
            const std::size_t end = line.find_first_of(" \t\r\n", start);
            if (end == std::string::npos) {
                tokens.push_back(line.substr(start));
                pos = line.size();
            } else {
                tokens.push_back(line.substr(start, end - start));
                pos = end;
            }
        }
    }
    return tokens;
}

} // namespace

bool TimeoutMonitor::load_from_file(const std::string& config_path,
                                    const std::string& log_path) {
    bool loaded = false; // [15.5] 单一出口结果变量
    log_path_   = log_path;
    std::ifstream ifs(config_path);

    if (ifs.is_open() == false) { // [14.4] 显式布尔判断
        std::cerr << "[WD] 无法打开超时配置文件: " << config_path << "\n";
    } else {
        monitors_.clear();
        auto now = std::chrono::steady_clock::now();
        std::string line;

        while (static_cast<bool>(std::getline(ifs, line)) == true) { // [14.4]
            const std::vector<std::string> tokens = split_whitespace(line);
            if ((tokens.size() >= 3U) && (tokens[0U][0U] != '#')) { // [12.1][10.4]
                MonitorItem item;
                item.can_id     = static_cast<uint32_t>(std::stoul(tokens[0U], nullptr, 0));
                item.name       = tokens[1U];
                item.timeout_ms = static_cast<int64_t>(std::stoll(tokens[2U]));
                item.is_timeout = false;
                item.last_seen  = now;
                monitors_[item.can_id] = item;
            }
        }
        loaded = true;
    }

    return loaded;
}

void TimeoutMonitor::feed(uint32_t can_id) {
    auto it = monitors_.find(can_id);
    if (it != monitors_.end()) { // [15.5] 单一出口，不提前 return
        auto& item     = it->second;
        item.last_seen = std::chrono::steady_clock::now();

        if (item.is_timeout == true) { // [14.4]
            item.is_timeout = false;
            std::ostringstream oss;
            oss << "CAN_ID=0x" << std::hex << std::uppercase << item.can_id << std::dec
                << " (" << item.name << ") 通信已恢复正常";
            write_log("RECOVERED", oss.str());
        }
    }
}

void TimeoutMonitor::check_timeouts() {
    auto now = std::chrono::steady_clock::now();

    // 用经典迭代器循环替代范围 for，消除冒号 10.4 误报
    for (auto it = monitors_.begin(); it != monitors_.end(); ++it) {
        auto& item = it->second;
        const int64_t elapsed_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - item.last_seen).count();

        // [12.1] 显式加括号，[14.4] 显式布尔比较
        if ((elapsed_ms > item.timeout_ms) && (item.is_timeout == false)) {
            item.is_timeout = true;
            std::ostringstream oss;
            oss << "CAN_ID=0x" << std::hex << std::uppercase << item.can_id << std::dec
                << " (" << item.name << ") 周期报文超时丢失! 已中断 "
                << std::to_string(elapsed_ms) << "ms (阈值 "
                << std::to_string(item.timeout_ms) << "ms)";
            write_log("FAULT", oss.str());
        }
    }
}

bool TimeoutMonitor::is_timed_out(uint32_t can_id) const {
    bool result = false; // [15.5] 单一出口
    auto it = monitors_.find(can_id);
    if (it != monitors_.end()) {
        result = it->second.is_timeout;
    }
    return result;
}

void TimeoutMonitor::write_log(const std::string& level, const std::string& message) {
    // [18.4] 用 append 拼接，避免 "[" + str 被误判为指针加法
    std::string record;
    record.append("[");
    record.append(current_time_str());
    record.append("] [");
    record.append(level);
    record.append("] ");
    record.append(message);

    std::cerr << record << "\n";

    std::ofstream ofs(log_path_, std::ios::app);
    if (ofs.is_open() == true) { // [14.4]
        ofs << record << std::endl;
    }
}

} // namespace gw
