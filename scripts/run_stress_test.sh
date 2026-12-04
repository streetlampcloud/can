#!/usr/bin/env bash
set -u

PROJECT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${PROJECT_DIR}/build"
PROBE_SCRIPT="${PROJECT_DIR}/scripts/measure_latency.py"
VG_LOG="/tmp/valgrind_gateway.log"
CANGEN_PIDS=()
GW_PID=""

# 自动扫尾：无论正常结束还是 Ctrl+C 中断，确保后台进程全清理
cleanup() {
    if [ ${#CANGEN_PIDS[@]} -gt 0 ]; then
        kill "${CANGEN_PIDS[@]}" 2>/dev/null || true
        wait "${CANGEN_PIDS[@]}" 2>/dev/null || true
        CANGEN_PIDS=()
    fi
    if [ -n "${GW_PID}" ]; then
        kill -INT "${GW_PID}" 2>/dev/null || true
        wait "${GW_PID}" 2>/dev/null || true
        GW_PID=""
    fi
}
trap cleanup EXIT INT TERM

# 启动 5 路 cangen 混合流量（正常帧 + 异常帧）
start_traffic() {
    local gap_ms="$1"
    CANGEN_PIDS=()
    cangen vcan0 -g "${gap_ms}" -I 100 -L 8 -D r >/dev/null 2>&1 & CANGEN_PIDS+=($!) # 正常: EngineData(SCALE)
    cangen vcan0 -g "${gap_ms}" -I 200 -L 8 -D r >/dev/null 2>&1 & CANGEN_PIDS+=($!) # 正常: VehicleSpeed(SET)
    cangen vcan0 -g "${gap_ms}" -I 300 -L 8 -D r >/dev/null 2>&1 & CANGEN_PIDS+=($!) # 异常: DROP 拦截压测
    cangen vcan0 -g "${gap_ms}" -R               >/dev/null 2>&1 & CANGEN_PIDS+=($!) # 异常: RTR 远程帧
    cangen vcan0 -g "${gap_ms}" -e -L r -D r     >/dev/null 2>&1 & CANGEN_PIDS+=($!) # 异常: 29位扩展+随机长度DLC
}

stop_traffic() {
    if [ ${#CANGEN_PIDS[@]} -gt 0 ]; then
        kill "${CANGEN_PIDS[@]}" 2>/dev/null || true
        wait "${CANGEN_PIDS[@]}" 2>/dev/null || true
        CANGEN_PIDS=()
    fi
}

echo ">>> [0/2] 检查 vcan0 / vcan1 虚拟总线..."
if ! ip link show vcan0 >/dev/null 2>&1 || ! ip link show vcan1 >/dev/null 2>&1; then
    sudo modprobe vcan
    sudo ip link add dev vcan0 type vcan 2>/dev/null || true
    sudo ip link add dev vcan1 type vcan 2>/dev/null || true
    sudo ip link set up vcan0
    sudo ip link set up vcan1
fi

echo ""
echo ">>> [1/2] 阶段一：高负载正常帧 + 异常帧压测（延迟与丢帧率统计）"
cd "${BUILD_DIR}"
./can_gateway > /tmp/gw_stress.log 2>&1 &
GW_PID=$!
sleep 0.5

start_traffic 2
python3 "${PROBE_SCRIPT}" --count 500 --interval-ms 5
stop_traffic

kill -INT "${GW_PID}" 2>/dev/null || true
wait "${GW_PID}" 2>/dev/null || true
GW_PID=""

echo ""
echo ">>> [2/2] 阶段二：Valgrind 内存泄漏体检（混合流量持续注入 3 秒）"
if ! command -v valgrind >/dev/null 2>&1; then
    echo "[ERROR] 未检测到 valgrind，请先执行: sudo apt install -y valgrind"
    exit 1
fi

rm -f "${VG_LOG}"
valgrind --leak-check=full \
         --show-leak-kinds=all \
         --track-origins=yes \
         --log-file="${VG_LOG}" \
         ./can_gateway > /tmp/gw_valgrind_stdout.log 2>&1 &
GW_PID=$!
sleep 1.5  # Valgrind 启动较慢，多等 1.5 秒让网关就位

start_traffic 5
sleep 3
stop_traffic

# 发送温柔的 SIGINT 让网关走出主循环、析构全部对象并输出内存账单
kill -INT "${GW_PID}" 2>/dev/null || true
wait "${GW_PID}" 2>/dev/null || true
GW_PID=""

echo "========== Valgrind 内存体检摘要 =========="
grep -E "LEAK SUMMARY|definitely lost|indirectly lost|possibly lost|still reachable|ERROR SUMMARY" "${VG_LOG}" || cat "${VG_LOG}"
echo "==========================================="
echo "完整 Valgrind 报告路径: ${VG_LOG}"