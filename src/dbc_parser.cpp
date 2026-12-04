#include "dbc_parser.hpp"
#include <fstream>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <regex>

namespace gw {

namespace {

uint64_t extract_raw_bits(const uint8_t data[8],
                          uint8_t start_bit,
                          uint8_t length,
                          ByteOrder order) {
    uint64_t raw = 0;
    if (length == 0 || length > 64) return 0;

    if (order == ByteOrder::Intel) {
        for (uint8_t i = 0; i < length; ++i) {
            uint8_t pos      = start_bit + i;
            uint8_t byte_idx = pos / 8;
            uint8_t bit_idx  = pos % 8;
            if (byte_idx >= 8) break;

            uint64_t bit = (data[byte_idx] >> bit_idx) & 1ULL;
            raw |= (bit << i);
        }
    } else {
        int byte_idx = start_bit / 8;
        int bit_idx  = start_bit % 8;
        for (uint8_t i = 0; i < length; ++i) {
            if (byte_idx < 0 || byte_idx >= 8) break;

            uint64_t bit = (data[byte_idx] >> bit_idx) & 1ULL;
            raw = (raw << 1) | bit;

            if (bit_idx == 0) {
                ++byte_idx;
                bit_idx = 7;
            } else {
                --bit_idx;
            }
        }
    }
    return raw;
}

void insert_raw_bits(uint8_t data[8],
                     uint8_t start_bit,
                     uint8_t length,
                     ByteOrder order,
                     uint64_t raw) {
    if (length == 0 || length > 64) return;

    if (order == ByteOrder::Intel) {
        for (uint8_t i = 0; i < length; ++i) {
            uint8_t pos      = start_bit + i;
            uint8_t byte_idx = pos / 8;
            uint8_t bit_idx  = pos % 8;
            if (byte_idx >= 8) break;

            uint8_t bit = static_cast<uint8_t>((raw >> i) & 1ULL);
            data[byte_idx] &= static_cast<uint8_t>(~(1U << bit_idx));
            data[byte_idx] |= static_cast<uint8_t>(bit << bit_idx);
        }
    } else {
        int byte_idx = start_bit / 8;
        int bit_idx  = start_bit % 8;
        for (uint8_t i = 0; i < length; ++i) {
            if (byte_idx < 0 || byte_idx >= 8) break;

            // Motorola 从最高位往低位写入
            uint8_t bit = static_cast<uint8_t>((raw >> (length - 1 - i)) & 1ULL);
            data[byte_idx] &= static_cast<uint8_t>(~(1U << bit_idx));
            data[byte_idx] |= static_cast<uint8_t>(bit << bit_idx);

            if (bit_idx == 0) {
                ++byte_idx;
                bit_idx = 7;
            } else {
                --bit_idx;
            }
        }
    }
}

} // namespace

double DbcSignal::decode(const uint8_t data[8]) const {
    uint64_t raw = extract_raw_bits(data, start_bit, length, byte_order);

    if (is_signed && length > 0 && length < 64) {
        if (raw & (1ULL << (length - 1))) {
            raw |= (~0ULL << length); // 补码符号位扩展
        }
        return static_cast<double>(static_cast<int64_t>(raw)) * scale + offset;
    }
    return static_cast<double>(raw) * scale + offset;
}

void DbcSignal::encode(double physical_val, uint8_t data[8]) const {
    if (scale == 0.0) return;

    // 限幅保护，防止写入越界值
    if (max_val > min_val) {
        physical_val = std::clamp(physical_val, min_val, max_val);
    }

    double raw_double = std::round((physical_val - offset) / scale);
    uint64_t raw = 0;

    if (is_signed) {
        raw = static_cast<uint64_t>(static_cast<int64_t>(raw_double));
    } else {
        raw = (raw_double < 0.0) ? 0ULL : static_cast<uint64_t>(raw_double);
    }

    if (length > 0 && length < 64) {
        raw &= ((1ULL << length) - 1ULL); // 截取低 length 位
    }

    insert_raw_bits(data, start_bit, length, byte_order, raw);
}
const DbcSignal* DbcMessage::find_signal(const std::string& sig_name) const {
    for (const auto& sig : signals) {
        if (sig.name == sig_name) return &sig;
    }
    return nullptr;
}
bool DbcDatabase::load_from_file(const std::string& filepath) {
    std::ifstream ifs(filepath);
    if (!ifs.is_open()) {
        std::cerr << "[DBC] 无法打开文件: " << filepath << "\n";
        return false;
    }

    messages_.clear();

    static const std::regex bo_regex(
        R"(^\s*BO_\s+(\d+)\s+(\w+)\s*:\s*(\d+)\s+(\w+))");
    static const std::regex sg_regex(
        R"RE(^\s*SG_\s+(\w+)\s*:\s*(\d+)\|(\d+)@([01])([+-])\s*\(([^,]+),([^)]+)\)\s*\[([^|]+)\|([^\]]+)\]\s*"([^"]*)")RE");

    std::string line;
    DbcMessage* current_msg = nullptr;

    while (std::getline(ifs, line)) {
        std::smatch m;
        if (std::regex_search(line, m, bo_regex)) {
            DbcMessage msg;
            msg.id     = static_cast<uint32_t>(std::stoul(m[1].str()));
            msg.name   = m[2].str();
            msg.dlc    = static_cast<uint8_t>(std::stoul(m[3].str()));
            msg.sender = m[4].str();

            messages_[msg.id] = std::move(msg);
            current_msg       = &messages_[msg.id];
        } else if (current_msg && std::regex_search(line, m, sg_regex)) {
            DbcSignal sig;
            sig.name       = m[1].str();
            sig.start_bit  = static_cast<uint8_t>(std::stoul(m[2].str()));
            sig.length     = static_cast<uint8_t>(std::stoul(m[3].str()));
            sig.byte_order = (m[4].str() == "1") ? ByteOrder::Intel : ByteOrder::Motorola;
            sig.is_signed  = (m[5].str() == "-");
            sig.scale      = std::stod(m[6].str());
            sig.offset     = std::stod(m[7].str());
            sig.min_val    = std::stod(m[8].str());
            sig.max_val    = std::stod(m[9].str());
            sig.unit       = m[10].str();

            current_msg->signals.push_back(std::move(sig));
        }
    }
    return !messages_.empty();
}

const DbcMessage* DbcDatabase::find_message(uint32_t can_id) const {
    auto it = messages_.find(can_id);
    return (it != messages_.end()) ? &it->second : nullptr;
}

} // namespace gw
