#pragma once

#include <cstdint>
#include <netinet/in.h>
#include <string>
#include <unordered_set>

namespace gw {

enum class EthProto { Udp, Tcp };

// 强制 1 字节紧凑对齐，确保发往以太网的包严格为 16 字节
#pragma pack(push, 1)
struct EthCanPacket {
    uint16_t magic;    // 0xAA55 (网络字节序)
    uint32_t can_id;   // CAN ID (网络字节序)
    uint8_t  dlc;      // 有效长度 0~8
    uint8_t  reserved; // 预留 0x00
    uint8_t  data[8];  // CAN 载荷
};
#pragma pack(pop)
static_assert(sizeof(EthCanPacket) == 16, "EthCanPacket 必须是 16 字节");

class EthBridge {
public:
    EthBridge() = default;
    ~EthBridge();

    bool load_from_file(const std::string& config_path);
    void close();

    // 若 can_id 在白名单中，则封包发送到以太网端
    bool send_can_frame(uint32_t can_id, uint8_t dlc, const uint8_t data[8]);

    std::size_t forward_count() const { return forward_ids_.size(); }

private:
    bool init_socket();

    EthProto    proto_ = EthProto::Udp;
    std::string ip_    = "127.0.0.1";
    uint16_t    port_  = 9000;

    int                     fd_ = -1;
    struct sockaddr_in      dest_addr_ {};
    std::unordered_set<uint32_t> forward_ids_;
};

} // namespace gw
