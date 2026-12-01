#!/usr/bin/env python3
"""Stage 2.2 integration checks. Run on Linux with ports 8000 and 9001 free."""

from contextlib import ExitStack
from pathlib import Path
import os
import select
import socket
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[1]
BINARY = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/epoll_tcp_proxy"
LISTENER = ("127.0.0.1", 8000)
UPSTREAM = ("127.0.0.1", 9001)


def wait_for(condition, message):
    deadline = time.monotonic() + 3
    while time.monotonic() < deadline:
        if condition():
            return
        time.sleep(0.02)
    raise AssertionError(message)


def fd_count(server):
    return len(list(Path(f"/proc/{server.pid}/fd").iterdir()))


def cpu_ticks(server):
    fields = Path(f"/proc/{server.pid}/stat").read_text().rsplit(")", 1)[1].split()
    return int(fields[11]) + int(fields[12])


def expect_closed(peer):
    try:
        assert peer.recv(1) == b"", "expected the proxy to close the connection"
    except ConnectionResetError:
        pass


def check_sessions(server, log, upstream):
    wait_for(lambda: "[listen]" in log(), "proxy did not start")
    baseline = fd_count(server)

    # The upstream port is bound but not listening yet.
    with socket.create_connection(LISTENER, timeout=2) as client:
        expect_closed(client)
    wait_for(lambda: "upstream connect failed" in log(), "refused connect was not logged")
    assert "[connected]" not in log() and "[client-ready]" not in log()
    wait_for(lambda: fd_count(server) == baseline, "refused connect leaked a descriptor")
    if "connect(upstream, SO_ERROR)" in log():
        print("[PASS] refused connect checked via SO_ERROR")
    else:
        print("[PASS] immediate connect failure")

    upstream.listen()
    with socket.create_connection(LISTENER, timeout=2) as client:
        client.sendall(b"\x00pending")
        backend, _ = upstream.accept()
        with backend:
            wait_for(lambda: "[client-ready]" in log(), "client read readiness was not enabled")
            lines = log().splitlines()
            connected = next(line for line in lines if line.startswith("[connected] "))
            ready = connected.replace("[connected]", "[client-ready]", 1)
            assert lines.index(connected) < lines.index(ready), "client read enabled before connect"

            before = cpu_ticks(server)
            assert not select.select([backend], [], [], 0.5)[0], "2.2 must not forward data"
            assert log().count("[client-ready]") == 1, "client readiness repeated despite no reads"
            assert cpu_ticks(server) - before <= max(1, os.sysconf("SC_CLK_TCK") // 10), (
                "pending data kept the LT event loop busy"
            )
        expect_closed(client)
    wait_for(lambda: fd_count(server) == baseline, "backend disconnect leaked a descriptor")
    print("[PASS] same proxy recovered; one client read event, no relay or busy loop")

    connected_count = log().count("[connected]")
    for batch in range(4):
        with ExitStack() as clients, ExitStack() as backends:
            for _ in range(16):
                clients.enter_context(socket.create_connection(LISTENER, timeout=2))
            peers = [backends.enter_context(upstream.accept()[0]) for _ in range(16)]
            wait_for(lambda: log().count("[connected]") == connected_count + 16 * (batch + 1),
                     "not all simultaneous sessions connected")
            assert fd_count(server) == baseline + 32, "expected two sockets per live session"
            clients.close()
            for peer in peers:
                peer.settimeout(2)
                expect_closed(peer)
        wait_for(lambda: fd_count(server) == baseline, "client disconnects leaked descriptors")

    sessions = [line for line in log().splitlines() if line.startswith("[connected] ")]
    assert len(sessions) == len(set(sessions)), "session ID was reused"
    assert server.poll() is None, "proxy exited unexpectedly"
    print(f"[PASS] 64 sessions in 4 batches; fd count returned to {baseline}")


def main():
    with tempfile.TemporaryDirectory(prefix="epoll-stage2-") as directory, socket.socket() as upstream:
        # Protect against accidentally exercising an existing listener on either port.
        for address in (LISTENER, UPSTREAM):
            with socket.socket() as probe:
                probe.settimeout(1)
                if probe.connect_ex(address) == 0:
                    raise RuntimeError(f"stop the existing listener at {address} before testing")

        upstream.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        upstream.bind(UPSTREAM)
        upstream.settimeout(3)

        log_path = Path(directory) / "server.log"

        def log():
            return log_path.read_text(encoding="utf-8", errors="replace")

        with log_path.open("w", encoding="utf-8") as output:
            server = subprocess.Popen([str(BINARY)], stdout=output, stderr=subprocess.STDOUT)
            try:
                check_sessions(server, log, upstream)
            except Exception:
                print(log(), file=sys.stderr)
                raise
            finally:
                if server.poll() is None:
                    server.terminate()
                try:
                    server.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    server.kill()
                    server.wait()


if __name__ == "__main__":
    main()
