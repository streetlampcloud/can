#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace gw {

enum class ByteOrder {
    Motorola = 0, // @0 大端：start_bit 为最高位 MSB
    Intel    = 1  // @1 小端：start_bit 为最低位 LSB
};

struct DbcSignal {
    std::string name;
    uint8_t     start_bit  = 0;
    uint8_t     length     = 0;
    ByteOrder   byte_order = ByteOrder::Intel;
    bool        is_signed  = false;
    double      scale      = 1.0;
    double      offset     = 0.0;
    double      min_val    = 0.0;
    double      max_val    = 0.0;
    std::string unit;

    double decode(const uint8_t data[8]) const;
    void   encode(double physical_val, uint8_t data[8]) const;
};

struct DbcMessage {
    uint32_t               id = 0;
    std::string            name;
    uint8_t                dlc = 8;
    std::string            sender;
    std::vector<DbcSignal> signals;

    const DbcSignal* find_signal(const std::string& sig_name) const;
};

class DbcDatabase {
public:
    bool load_from_file(const std::string& filepath);
    const DbcMessage* find_message(uint32_t can_id) const;
    std::size_t message_count() const { return messages_.size(); }

private:
    std::unordered_map<uint32_t, DbcMessage> messages_;
};

} // namespace gw
