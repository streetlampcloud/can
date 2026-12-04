#include "dbc_parser.hpp"
#include "eth_bridge.hpp"

#include <arpa/inet.h>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

// 拆开 16 字节以太网包，校验帧头并用 DBC 打印物理信号
void handle_packet(const gw::EthCanPacket& pkt, const gw::DbcDatabase& dbc) {
    uint16_t magic = ntohs(pkt.magic); // 网络大端 -> 本机字节序
    if (magic != 0xAA55) {
        std::cerr << "[ETH-RX] 帧头错误: 0x" << std::hex << magic << std::dec << "\n";
        return;
    }

    uint32_t can_id = ntohl(pkt.can_id);
    std::cout << "[ETH-RX] 收到 0x" << std::hex << std::uppercase << can_id << std::dec
              << " [DLC=" << static_cast<int>(pkt.dlc) << "] ";

    if (const auto* msg = dbc.find_message(can_id)) {
        std::cout << "(" << msg->name << "): ";
        for (const auto& sig : msg->signals) {
            std::cout << sig.name << "=" << std::fixed << std::setprecision(2)
                      << sig.decode(pkt.data) << sig.unit << "  ";
        }
    }
    std::cout << "\n";
}

int main(int argc, char* argv[]) {
    std::string mode = (argc > 1) ? argv[1] : "udp"; // "udp" 或 "tcp"
    uint16_t    port = (argc > 2) ? static_cast<uint16_t>(std::stoi(argv[2])) : 9000;

    gw::DbcDatabase dbc;
    if (!dbc.load_from_file("../config/vehicle.dbc")) return 1;

    int sock_type = (mode == "tcp") ? SOCK_STREAM : SOCK_DGRAM;
    int fd = ::socket(AF_INET, sock_type, 0);
    if (fd < 0) return 1;

    int opt = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr {};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY; // 监听本机所有网卡
    addr.sin_port        = htons(port);

    if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "[ETH-RX] bind 失败 (端口可能被占用)\n";
        ::close(fd);
        return 1;
    }

    if (mode == "udp") {
        std::cout << "[ETH-RX] UDP 接收端已启动，监听端口 " << port << "...\n";
        while (true) {
            gw::EthCanPacket pkt {};
            ssize_t n = ::recvfrom(fd, &pkt, sizeof(pkt), 0, nullptr, nullptr);
            if (n == static_cast<ssize_t>(sizeof(pkt))) {
                handle_packet(pkt, dbc);
            }
        }
    } else {
        ::listen(fd, 5);
        std::cout << "[ETH-RX] TCP 接收端已启动，等待网关连接端口 " << port << "...\n";
        while (true) {
            int client_fd = ::accept(fd, nullptr, nullptr); // 接受网关连入
            if (client_fd < 0) continue;
            std::cout << "[ETH-RX] >>> 网关已通过 TCP 连入！\n";

            while (true) {
                gw::EthCanPacket pkt {};
                ssize_t n = ::recv(client_fd, &pkt, sizeof(pkt), MSG_WAITALL);
                if (n != static_cast<ssize_t>(sizeof(pkt))) {
                    std::cout << "[ETH-RX] <<< 网关已断开 TCP 连接\n";
                    break;
                }
                handle_packet(pkt, dbc);
            }
            ::close(client_fd);
        }
    }

    ::close(fd);
    return 0;
}
