#!/usr/bin/env python3
"""Check LT relay on Linux. Leave loopback ports 8000 and 9001 free."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import random
import select
import socket
import socketserver
import subprocess
import sys
import tempfile
import threading
import time


ROOT = Path(__file__).resolve().parents[1]
LISTENER = ("127.0.0.1", 8000)
UPSTREAM = ("127.0.0.1", 9001)
IO_TIMEOUT = 8


class EchoHandler(socketserver.BaseRequestHandler):
    def handle(self):
        self.request.settimeout(IO_TIMEOUT)
        while data := self.request.recv(8192):
            self.request.sendall(data)


class EchoServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


def wait_for(condition, message):
    deadline = time.monotonic() + IO_TIMEOUT
    while time.monotonic() < deadline:
        if condition():
            return
        time.sleep(0.02)
    raise AssertionError(message)


def fd_count(proxy):
    return len(list(Path(f"/proc/{proxy.pid}/fd").iterdir()))


def cpu_ticks(proxy):
    fields = Path(f"/proc/{proxy.pid}/stat").read_text().rsplit(")", 1)[1].split()
    return int(fields[11]) + int(fields[12])


def send_fragments(client, payload, rng):
    offset = 0
    while offset < len(payload):
        end = offset + rng.randint(1, 8192)
        client.sendall(payload[offset:end])
        offset = end


def exchange(client, size, seed, read_delay=0):
    rng = random.Random(seed)
    payload = rng.randbytes(size)
    received = bytearray()
    # Sending and receiving overlap so a large echo cannot block the writer.
    with ThreadPoolExecutor(max_workers=1) as writer:
        sent = writer.submit(send_fragments, client, payload, rng)
        if read_delay:
            time.sleep(read_delay)
        while len(received) < size:
            chunk = client.recv(min(65536, size - len(received)))
            assert chunk, f"unexpected EOF after {len(received)}/{size} bytes"
            received.extend(chunk)
        sent.result()
    assert received == payload, f"echo mismatch: size={size}, seed={seed}"


def check_relay(proxy, echo, log_path):
    wait_for(lambda: "[listen]" in log_path.read_text(), "proxy did not start")
    baseline = fd_count(proxy)

    # The backend is bound but not listening. It will start without restarting the proxy.
    with socket.create_connection(LISTENER, timeout=IO_TIMEOUT) as client:
        assert client.recv(1) == b"", "refused upstream must close the client connection"
    wait_for(lambda: "upstream connect failed" in log_path.read_text(), "connect failure not logged")
    wait_for(lambda: fd_count(proxy) == baseline, "refused connect leaked a descriptor")
    print("[PASS] refused backend cleaned up without stopping the proxy")

    echo.server_activate()
    backend = threading.Thread(target=echo.serve_forever, daemon=True)
    backend.start()
    try:
        with socket.create_connection(LISTENER, timeout=IO_TIMEOUT) as client:
            for size in (1, 1023, 16384, 65536, 65537):
                exchange(client, size, seed=size)
            exchange(client, 8 * 1024 * 1024, seed=42, read_delay=0.2)
            print("[PASS] exact binary echo for 1 byte to 8 MiB with random fragments")

            before = cpu_ticks(proxy)
            assert not select.select([client], [], [], 0.5)[0], "unexpected data or EOF after echo"
            ticks = cpu_ticks(proxy) - before
            assert ticks <= max(1, os.sysconf("SC_CLK_TCK") // 10), "idle relay is busy-looping"
            print(f"[PASS] idle connected session: {ticks} CPU ticks in 0.5 s")

        barrier = threading.Barrier(8, timeout=IO_TIMEOUT)

        def run_client(index):
            with socket.create_connection(LISTENER, timeout=IO_TIMEOUT) as client:
                barrier.wait()
                exchange(client, 256 * 1024 + index, seed=100 + index)

        with ThreadPoolExecutor(max_workers=8) as clients:
            list(clients.map(run_client, range(8)))
        wait_for(lambda: fd_count(proxy) == baseline, "completed relay sessions leaked descriptors")
        assert proxy.poll() is None, "proxy exited unexpectedly"
        print(f"[PASS] 8 concurrent clients: isolated byte-perfect echoes, fd count back to {baseline}")
    finally:
        echo.shutdown()
        backend.join()


def main():
    binary = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/epoll_tcp_proxy"
    # WSL1 may allow another SO_REUSEADDR listener to bind the same address.
    for address in (LISTENER, UPSTREAM):
        with socket.socket() as probe:
            probe.settimeout(1)
            if probe.connect_ex(address) == 0:
                raise RuntimeError(f"stop the existing listener at {address} before testing")

    with tempfile.TemporaryDirectory(prefix="epoll-relay-") as directory, \
            EchoServer(UPSTREAM, EchoHandler, bind_and_activate=False) as echo:
        echo.server_bind()
        log_path = Path(directory) / "proxy.log"
        with log_path.open("w", encoding="utf-8") as output:
            proxy = subprocess.Popen([str(binary)], stdout=output, stderr=subprocess.STDOUT)
            try:
                check_relay(proxy, echo, log_path)
            except Exception:
                print(log_path.read_text(), file=sys.stderr)
                raise
            finally:
                if proxy.poll() is None:
                    proxy.terminate()
                try:
                    proxy.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proxy.kill()
                    proxy.wait()


if __name__ == "__main__":
    main()
