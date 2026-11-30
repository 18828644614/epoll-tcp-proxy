#!/usr/bin/env python3
"""阶段 1 集成检查：在 Linux 上运行，测试期间使用 127.0.0.1:8000。"""

import concurrent.futures
from pathlib import Path
import os
import platform
import socket
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[1]
BINARY = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/epoll_tcp_proxy"
ADDRESS = ("127.0.0.1", 8000)


def launch(log_path):
    with log_path.open("w", encoding="utf-8") as output:
        return subprocess.Popen([str(BINARY)], stdout=output, stderr=subprocess.STDOUT)


def wait_ready(process, log_path):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        text = log_path.read_text(encoding="utf-8")
        if process.poll() is not None:
            raise RuntimeError(f"服务器启动失败（请确认 8000 端口空闲）：\n{text}")
        if "[listen] 127.0.0.1:8000" in text:
            return
        time.sleep(0.02)
    raise RuntimeError("服务器未在 5 秒内就绪")


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=3)


def connect_once(_):
    with socket.create_connection(ADDRESS, timeout=2) as client:
        assert client.recv(1) == b"", "阶段 1 应在接入后关闭客户端"


def fd_count(process):
    return len(list(Path(f"/proc/{process.pid}/fd").iterdir()))


def cpu_ticks(process):
    fields = Path(f"/proc/{process.pid}/stat").read_text().rsplit(")", 1)[1].split()
    return int(fields[11]) + int(fields[12])


def wsl1_reuseaddr_quirk():
    if not platform.release().lower().endswith("-microsoft"):
        return False
    with socket.socket() as first, socket.socket() as second:
        for listener in (first, second):
            listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        first.bind(("127.0.0.1", 0))
        first.listen()
        try:
            second.bind(first.getsockname())
            second.listen()
        except OSError:
            return False
        return True


def main():
    if not BINARY.is_file():
        raise RuntimeError(f"请先构建程序：{BINARY}")

    with tempfile.TemporaryDirectory(prefix="epoll-stage1-") as directory:
        log_path = Path(directory) / "server.log"
        server = launch(log_path)
        try:
            wait_ready(server, log_path)
            print("[PASS] startup and listen")
            baseline_fds = fd_count(server)

            connect_once(0)
            print("[PASS] accept followed by EOF")

            with concurrent.futures.ThreadPoolExecutor(max_workers=16) as pool:
                for _ in range(4):
                    list(pool.map(connect_once, range(16)))
            assert fd_count(server) == baseline_fds, "连接处理后文件描述符数量未回落"
            print(f"[PASS] 64 connections in 4 batches; fd count stays {baseline_fds}")

            if wsl1_reuseaddr_quirk():
                print("[SKIP] occupied port: reproduced WSL1 SO_REUSEADDR quirk")
            else:
                conflict = subprocess.run(
                    [str(BINARY)], capture_output=True, text=True, timeout=5
                )
                assert conflict.returncode != 0, "端口冲突应返回失败"
                assert "bind" in conflict.stderr, conflict.stderr
                print("[PASS] occupied port reports bind failure")

            before = cpu_ticks(server)
            time.sleep(0.5)
            idle_ticks = cpu_ticks(server) - before
            assert idle_ticks <= max(1, os.sysconf("SC_CLK_TCK") // 10), (
                f"空闲 0.5 秒使用了 {idle_ticks} 个 CPU ticks，疑似忙循环"
            )
            print(f"[PASS] idle CPU: {idle_ticks} ticks over 0.5 seconds")
            assert server.poll() is None, "服务器意外退出"
        finally:
            stop(server)

        restarted = launch(log_path)
        try:
            wait_ready(restarted, log_path)
            connect_once(0)
            print("[PASS] restart and bind the same address after exit")
        finally:
            stop(restarted)

    print("Stage 1 checks finished; any SKIP above remains unverified.")


if __name__ == "__main__":
    main()
