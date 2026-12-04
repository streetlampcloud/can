#include "socket_can.hpp"

#include <cerrno>
#include <cstring>
#include <iostream>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace gw {

SocketCan::~SocketCan() {
    close();
}

bool SocketCan::open(const std::string& ifname) {
    close();

    // 1. 创建 CAN RAW 套接字
    fd_ = ::socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd_ < 0) {
        std::cerr << "[SocketCAN] socket() 失败: " << std::strerror(errno) << "\n";
        return false;
    }

    // 2. 通过接口名获取内核网卡编号 ifindex
    struct ifreq ifr {};
    std::strncpy(ifr.ifr_name, ifname.c_str(), IFNAMSIZ - 1);
    if (::ioctl(fd_, SIOCGIFINDEX, &ifr) < 0) {
        std::cerr << "[SocketCAN] 找不到接口 " << ifname << ": " << std::strerror(errno) << "\n";
        close();
        return false;
    }

    // 3. 绑定套接字到指定 CAN 接口
    struct sockaddr_can addr {};
    addr.can_family  = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    if (::bind(fd_, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "[SocketCAN] bind(" << ifname << ") 失败: " << std::strerror(errno) << "\n";
        close();
        return false;
    }
    return true;
}

void SocketCan::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

int SocketCan::read_frame(struct can_frame& frame, int timeout_ms) {
    if (fd_ < 0) return -1;

    // 先用 poll 等最多 timeout_ms 毫秒，避免死等卡住主循环
    if (timeout_ms >= 0) {
        struct pollfd pfd {};
        pfd.fd     = fd_;
        pfd.events = POLLIN;
        int ret    = ::poll(&pfd, 1, timeout_ms);
        if (ret == 0) return 0;                        // 超时没帧
        if (ret < 0)  return (errno == EINTR) ? 0 : -1;
    }

    ssize_t n = ::read(fd_, &frame, sizeof(frame));
    if (n < 0) return (errno == EINTR) ? 0 : -1;
    return (n == static_cast<ssize_t>(sizeof(frame))) ? 1 : -1;
}

bool SocketCan::write_frame(const struct can_frame& frame) {
    if (fd_ < 0) return false;
    return ::write(fd_, &frame, sizeof(frame)) == static_cast<ssize_t>(sizeof(frame));
}

} // namespace gw
