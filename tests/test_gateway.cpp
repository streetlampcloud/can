#include "unity.h"
#include "dbc_parser.hpp"
#include "rule_engine.hpp"

void setUp(void) {}
void tearDown(void) {}

// [1] 冒烟测试：空规则引擎
void test_rule_engine_initial_empty(void) {
    gw::RuleEngine engine;
    TEST_ASSERT_EQUAL_UINT32(0U, static_cast<uint32_t>(engine.rule_count()));
}

// [2] Intel 小端 16 位无符号信号：编码 + 字节序检查 + 解码还原
void test_signal_intel_encode_decode(void) {
    gw::DbcSignal sig;
    sig.name       = "EngineRPM";
    sig.start_bit  = 0U;
    sig.length     = 16U;
    sig.byte_order = gw::ByteOrder::Intel;
    sig.is_signed  = false;
    sig.scale      = 0.25;
    sig.offset     = 0.0;
    sig.min_val    = 0.0;
    sig.max_val    = 16000.0;

    uint8_t data[8] = {0U};
    sig.encode(1000.0, data); // raw = 1000 / 0.25 = 4000 = 0x0FA0

    TEST_ASSERT_EQUAL_HEX8(0xA0U, data[0]); // 小端：低字节在前
    TEST_ASSERT_EQUAL_HEX8(0x0FU, data[1]); // 小端：高字节在后
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 1000.0, sig.decode(data));
}

// [3] Motorola 大端跨字节 12 位信号（非字节对齐）
void test_signal_motorola_cross_byte(void) {
    gw::DbcSignal sig;
    sig.name       = "SteerAngle";
    sig.start_bit  = 11U; // byte1 bit3 开始，跨到 byte2 bit7..0
    sig.length     = 12U;
    sig.byte_order = gw::ByteOrder::Motorola;
    sig.is_signed  = false;
    sig.scale      = 1.0;
    sig.offset     = 0.0;
    sig.min_val    = 0.0;
    sig.max_val    = 4095.0;

    uint8_t raw_frame[8] = {0x00U, 0x0AU, 0xBCU, 0U, 0U, 0U, 0U, 0U};
    // 0xABC = 2748
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 2748.0, sig.decode(raw_frame));

    uint8_t encoded[8] = {0U};
    sig.encode(2748.0, encoded);
    TEST_ASSERT_EQUAL_HEX8(0x0AU, encoded[1]);
    TEST_ASSERT_EQUAL_HEX8(0xBCU, encoded[2]);
}

// [4] 有符号负数信号：测试二进制补码编码与符号位扩展解码
void test_signal_signed_negative(void) {
    gw::DbcSignal sig;
    sig.name       = "Accel";
    sig.start_bit  = 0U;
    sig.length     = 8U;
    sig.byte_order = gw::ByteOrder::Intel;
    sig.is_signed  = true;
    sig.scale      = 1.0;
    sig.offset     = 0.0;
    sig.min_val    = -128.0;
    sig.max_val    = 127.0;

    uint8_t data[8] = {0U};
    sig.encode(-10.0, data); // -10 的 8 位补码是 0xF6 (246)

    TEST_ASSERT_EQUAL_HEX8(0xF6U, data[0]);
    TEST_ASSERT_DOUBLE_WITHIN(0.001, -10.0, sig.decode(data));
}

// [5] 带偏移量（如水温 offset=-40）且不破坏相邻字节
void test_signal_offset_and_neighbor_safe(void) {
    gw::DbcSignal sig;
    sig.name       = "CoolantTemp";
    sig.start_bit  = 8U;
    sig.length     = 8U;
    sig.byte_order = gw::ByteOrder::Intel;
    sig.is_signed  = false;
    sig.scale      = 1.0;
    sig.offset     = -40.0;
    sig.min_val    = -40.0;
    sig.max_val    = 215.0;

    uint8_t data[8] = {0xAAU, 0x00U, 0x55U, 0U, 0U, 0U, 0U, 0U};
    sig.encode(60.0, data); // raw = (60 - (-40)) / 1 = 100 = 0x64

    TEST_ASSERT_EQUAL_HEX8(0xAAU, data[0]); // 左邻居完好
    TEST_ASSERT_EQUAL_HEX8(0x64U, data[1]); // 目标字节正确
    TEST_ASSERT_EQUAL_HEX8(0x55U, data[2]); // 右邻居完好
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 60.0, sig.decode(data));
}

// [6] 异常边界：信号长度为 0 时不崩溃，安全返回 0
void test_signal_zero_length_boundary(void) {
    gw::DbcSignal sig;
    sig.start_bit = 0U;
    sig.length    = 0U;
    sig.scale     = 1.0;
    sig.offset    = 0.0;

    uint8_t data[8] = {0xFFU, 0xFFU, 0U, 0U, 0U, 0U, 0U, 0U};
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 0.0, sig.decode(data));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_rule_engine_initial_empty);
    RUN_TEST(test_signal_intel_encode_decode);
    RUN_TEST(test_signal_motorola_cross_byte);
    RUN_TEST(test_signal_signed_negative);
    RUN_TEST(test_signal_offset_and_neighbor_safe);
    RUN_TEST(test_signal_zero_length_boundary);
    return UNITY_END();
}
