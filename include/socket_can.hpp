#pragma once

#include <linux/can.h>
#include <string>

namespace gw {

class SocketCan {
public:
    SocketCan() = default;
    ~SocketCan(); // 析构时自动关闭 fd，防止资源泄漏（RAII 思想）

    bool open(const std::string& ifname);
    void close();

    // 返回值：1=收到一帧，0=超时无数据，-1=出错
    int  read_frame(struct can_frame& frame, int timeout_ms = 100);
    bool write_frame(const struct can_frame& frame);

private:
    int fd_ = -1;
};

} // namespace gw
