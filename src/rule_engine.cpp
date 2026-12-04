#include "rule_engine.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>

namespace gw {

bool RuleEngine::load_from_file(const std::string& filepath) {
    std::ifstream ifs(filepath);
    if (!ifs.is_open()) {
        std::cerr << "[RULE] 无法打开配置文件: " << filepath << "\n";
        return false;
    }

    rules_.clear();
    std::string line;

    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string action_str, id_str;

        // 读不到第一个词（空行）或以 # 开头（注释），直接跳过
        if (!(iss >> action_str) || action_str[0] == '#') continue;
        if (!(iss >> id_str)) continue;

        Rule rule;
        rule.can_id = static_cast<uint32_t>(std::stoul(id_str, nullptr, 0));

        if (action_str == "DROP") {
            rule.action = RuleAction::Drop;
            rules_.push_back(std::move(rule));
        } else if (action_str == "MODIFY") {
            std::string sig_name, op_str;
            double val = 0.0;
            if (!(iss >> sig_name >> op_str >> val)) continue;

            rule.action      = RuleAction::Modify;
            rule.signal_name = sig_name;
            rule.value       = val;

            if (op_str == "SET")        rule.op = ModifyOp::Set;
            else if (op_str == "SCALE") rule.op = ModifyOp::Scale;
            else if (op_str == "CLAMP") rule.op = ModifyOp::Clamp;
            else continue;

            rules_.push_back(std::move(rule));
        }
    }
    return true;
}

bool RuleEngine::process(uint32_t can_id, uint8_t data[8], const DbcDatabase& dbc) const {
    for (const auto& rule : rules_) {
        if (rule.can_id != can_id) continue;

        // 1. 过滤丢弃
        if (rule.action == RuleAction::Drop) {
            std::cout << "  [RULE] 过滤丢弃 0x" << std::hex << std::uppercase
                      << can_id << std::dec << "\n";
            return false;
        }

        // 2. 信号篡改：先用 DBC 解出旧值 -> 算出新值 -> 用 DBC 原地打包写回
        if (rule.action == RuleAction::Modify) {
            const auto* msg = dbc.find_message(can_id);
            if (!msg) continue;
            const auto* sig = msg->find_signal(rule.signal_name);
            if (!sig) continue;

            double old_val = sig->decode(data);
            double new_val = old_val;

            if (rule.op == ModifyOp::Set)        new_val = rule.value;
            else if (rule.op == ModifyOp::Scale) new_val = old_val * rule.value;
            else if (rule.op == ModifyOp::Clamp) new_val = std::min(old_val, rule.value);

            sig->encode(new_val, data);
            std::cout << "  [RULE] 篡改 " << rule.signal_name << ": "
                      << old_val << " -> " << new_val << sig->unit << "\n";
        }
    }
    return true; // 放行，允许转发到 vcan1
}

} // namespace gw
