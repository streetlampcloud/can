#!/usr/bin/env python3
import argparse
import select
import socket
import struct
import threading
import time

CAN_FRAME_FMT = "=IB3x8s"   # 对应 C 的 struct can_frame (共 16 字节)
PROBE_ID      = 0x555       # 专用于延迟/丢帧统计的探针 ID（未被规则拦截或修改）
PROBE_MAGIC   = 0xCAFEBABE  # 4 字节暗号，防止和 cangen 随机帧撞车
DROP_CHECK_ID = 0x300       # 规则里配置 DROP 的 ID，顺便校验是否 0 泄漏


def open_can_socket(iface: str) -> socket.socket:
    sock = socket.socket(socket.AF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
    sock.bind((iface,))
    return sock


def main() -> None:
    parser = argparse.ArgumentParser(description="CAN 网关转发延迟与丢帧率统计")
    parser.add_argument("--in-if", default="vcan0")
    parser.add_argument("--out-if", default="vcan1")
    parser.add_argument("--count", type=int, default=300, help="发送探针帧总数")
    parser.add_argument("--interval-ms", type=float, default=2.0, help="探针发送间隔(ms)")
    args = parser.parse_args()

    sock_in  = open_can_socket(args.in_if)
    sock_out = open_can_socket(args.out_if)

    send_times = {}
    recv_times = {}
    stats = {"vcan1_total": 0, "drop_leaks": 0}
    stop_event = threading.Event()

    # 出口监听线程：一直盯住 vcan1，收到帧立刻打上高精度时间戳
    def receiver() -> None:
        while not stop_event.is_set():
            ready, _, _ = select.select([sock_out], [], [], 0.05)
            if not ready:
                continue
            raw = sock_out.recv(16)
            t_out = time.monotonic_ns()
            can_id, dlc, data = struct.unpack(CAN_FRAME_FMT, raw)
            stats["vcan1_total"] += 1

            # 校验 DROP 规则的 0x300 是否意外泄漏到 vcan1
            if (can_id & 0x80000000) == 0 and (can_id & 0x7FF) == DROP_CHECK_ID:
                stats["drop_leaks"] += 1

            # 识别我们的探针帧（ID=0x555 且带暗号 0xCAFEBABE）
            if can_id == PROBE_ID and dlc == 8:
                seq, magic = struct.unpack(">II", data)
                if magic == PROBE_MAGIC and seq not in recv_times:
                    recv_times[seq] = t_out

    rx_thread = threading.Thread(target=receiver, daemon=True)
    rx_thread.start()
    time.sleep(0.1)  # 确保监听线程先就位

    # 入口持续发送探针帧，记录每一帧发出的高精度时间戳
    t_start = time.monotonic()
    interval_sec = args.interval_ms / 1000.0
    for seq in range(args.count):
        payload = struct.pack(">II", seq, PROBE_MAGIC)
        frame = struct.pack(CAN_FRAME_FMT, PROBE_ID, 8, payload)
        send_times[seq] = time.monotonic_ns()
        sock_in.send(frame)
        if interval_sec > 0:
            time.sleep(interval_sec)

    # 给在途帧留 0.5 秒“收尾落地时间”
    time.sleep(0.5)
    stop_event.set()
    rx_thread.join()
    elapsed = time.monotonic() - t_start

    sock_in.close()
    sock_out.close()

    # 计算延迟（毫秒）与丢帧率
    latencies_ms = []
    for seq, t_in in send_times.items():
        if seq in recv_times:
            latencies_ms.append((recv_times[seq] - t_in) / 1_000_000.0)

    sent = args.count
    received = len(latencies_ms)
    lost = sent - received
    loss_rate = (lost / sent) * 100.0 if sent > 0 else 0.0

    print("========== CAN 网关性能统计报告 ==========")
    print(f"测试耗时          : {elapsed:.2f} s")
    print(f"探针发送 / 接收   : {sent} / {received} 帧")
    print(f"丢帧数 / 丢帧率   : {lost} 帧 ({loss_rate:.2f}%)")
    print(f"vcan1 累计收到总帧: {stats['vcan1_total']} 帧 (含背景流量)")
    print(f"DROP(0x300) 泄漏数: {stats['drop_leaks']} 帧 (期望为 0)")
    if latencies_ms:
        latencies_ms.sort()
        avg_ms = sum(latencies_ms) / len(latencies_ms)
        min_ms = latencies_ms[0]
        p95_ms = latencies_ms[min(len(latencies_ms) - 1, int(len(latencies_ms) * 0.95))]
        max_ms = latencies_ms[-1]
        print(f"平均转发延迟      : {avg_ms:.3f} ms")
        print(f"最小 / P95 / 最大 : {min_ms:.3f} ms / {p95_ms:.3f} ms / {max_ms:.3f} ms")
    else:
        print("[WARN] 未收到任何探针帧，请检查 can_gateway 是否正在运行！")
    print("==========================================")


if __name__ == "__main__":
    main()
