#pragma once

#include "dbc_parser.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace gw {

enum class RuleAction { Drop, Modify };
enum class ModifyOp   { None, Set, Scale, Clamp };

struct Rule {
    RuleAction  action = RuleAction::Drop;
    uint32_t    can_id = 0;
    std::string signal_name;
    ModifyOp    op     = ModifyOp::None;
    double      value  = 0.0;
};

class RuleEngine {
public:
    bool load_from_file(const std::string& filepath);

    // 返回 true=放行转发到 vcan1，false=拦截丢弃
    // 注意：data[8] 没有加 const，因为命中 MODIFY 时要原地改写字节！
    bool process(uint32_t can_id, uint8_t data[8], const DbcDatabase& dbc) const;

    std::size_t rule_count() const { return rules_.size(); }

private:
    std::vector<Rule> rules_;
};

} // namespace gw
