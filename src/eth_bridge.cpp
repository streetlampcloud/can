#include "eth_bridge.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <sys/socket.h>
#include <unistd.h>

namespace gw {

EthBridge::~EthBridge() {
    close();
}

void EthBridge::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

bool EthBridge::load_from_file(const std::string& config_path) {
    std::ifstream ifs(config_path);
    if (!ifs.is_open()) {
        std::cerr << "[ETH] 无法打开桥接配置文件: " << config_path << "\n";
        return false;
    }

    forward_ids_.clear();
    std::string line;

    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string key;
        if (!(iss >> key) || key[0] == '#') continue;

        if (key == "PROTO") {
            std::string proto_str;
            if (iss >> proto_str >> ip_ >> port_) {
                proto_ = (proto_str == "TCP") ? EthProto::Tcp : EthProto::Udp;
            }
        } else if (key == "FORWARD") {
            std::string id_str;
            if (iss >> id_str) {
                uint32_t id = static_cast<uint32_t>(std::stoul(id_str, nullptr, 0));
                forward_ids_.insert(id);
            }
        }
    }

    // 填充目标 IP 和端口（网络字节序）
    std::memset(&dest_addr_, 0, sizeof(dest_addr_));
    dest_addr_.sin_family = AF_INET;
    dest_addr_.sin_port   = htons(port_);
    if (::inet_pton(AF_INET, ip_.c_str(), &dest_addr_.sin_addr) <= 0) {
        std::cerr << "[ETH] 非法目标 IP: " << ip_ << "\n";
        return false;
    }

    // UDP 立即建好 socket；TCP 尝试连接（对端未开也不阻止网关启动，发包时会自动重连）
    if (!init_socket() && proto_ == EthProto::Udp) {
        return false;
    }

    std::cout << "[ETH] 桥接已配置: " << (proto_ == EthProto::Tcp ? "TCP" : "UDP")
              << " -> " << ip_ << ":" << port_
              << " (白名单 " << forward_ids_.size() << " 个 ID)\n";
    return true;
}

bool EthBridge::init_socket() {
    close();

    int sock_type = (proto_ == EthProto::Tcp) ? SOCK_STREAM : SOCK_DGRAM;
    fd_ = ::socket(AF_INET, sock_type, 0);
    if (fd_ < 0) {
        std::cerr << "[ETH] socket() 失败: " << std::strerror(errno) << "\n";
        return false;
    }

    if (proto_ == EthProto::Tcp) {
        if (::connect(fd_, reinterpret_cast<struct sockaddr*>(&dest_addr_), sizeof(dest_addr_)) < 0) {
            std::cerr << "[ETH] TCP 暂未连上 " << ip_ << ":" << port_
                      << " (发包时将自动重连)\n";
            close();
            return false;
        }
        std::cout << "[ETH] TCP 已连接到 " << ip_ << ":" << port_ << "\n";
    }
    return true;
}

bool EthBridge::send_can_frame(uint32_t can_id, uint8_t dlc, const uint8_t data[8]) {
    // 1. 不在白名单里，不发往以太网
    if (forward_ids_.count(can_id) == 0) return false;

    // 2. 封装 16 字节二进制包（注意转网络字节序！）
    EthCanPacket pkt {};
    pkt.magic    = htons(0xAA55);
    pkt.can_id   = htonl(can_id);
    pkt.dlc      = (dlc > 8) ? 8 : dlc;
    pkt.reserved = 0;
    std::memcpy(pkt.data, data, pkt.dlc);

    // 3. 按 UDP 或 TCP 发送
    if (proto_ == EthProto::Udp) {
        ssize_t n = ::sendto(fd_, &pkt, sizeof(pkt), 0,
                             reinterpret_cast<const struct sockaddr*>(&dest_addr_),
                             sizeof(dest_addr_));
        return n == static_cast<ssize_t>(sizeof(pkt));
    } else {
        // TCP 断线自动重连
        if (fd_ < 0 && !init_socket()) return false;

        ssize_t n = ::send(fd_, &pkt, sizeof(pkt), MSG_NOSIGNAL);
        if (n != static_cast<ssize_t>(sizeof(pkt))) {
            std::cerr << "[ETH] TCP 发送失败，连接已断开，下次发包将重连\n";
            close();
            return false;
        }
        return true;
    }
}

} // namespace gw
