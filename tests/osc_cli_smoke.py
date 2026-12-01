#!/usr/bin/env python3
"""Exercise the headless OSC executable against independent loopback bytes."""

import queue
import socket
import subprocess
import sys
import threading

exe = sys.argv[1]
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
    peer.bind(("127.0.0.1", 0))
    peer.settimeout(4)
    port = str(peer.getsockname()[1])
    tx = subprocess.run(
        [exe, "cmd", "127.0.0.1", port, "gma3", 'Echo "BrassCue"'],
        capture_output=True, text=True, timeout=5, check=True,
    )
    packet, source = peer.recvfrom(1024)
    if packet != b'/gma3/cmd\0\0\0,s\0\0Echo "BrassCue"\0' or source[0] != "127.0.0.1":
        raise RuntimeError(repr(packet))
    if "sent locally" not in tx.stdout:
        raise RuntimeError(tx.stdout)
    conflict = subprocess.run(
        [exe, "listen", "127.0.0.1", port], capture_output=True, text=True, timeout=5,
    )
    if not conflict.returncode or "port is in use" not in conflict.stderr:
        raise RuntimeError(conflict.stderr)

with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
    peer.bind(("127.0.0.1", 0))
    port = peer.getsockname()[1]
listen = subprocess.Popen(
    [exe, "listen", "127.0.0.1", str(port), "/rx"], stdout=subprocess.PIPE,
    stderr=subprocess.PIPE, text=True,
)
def read_line(stream):
    result = queue.Queue(maxsize=1)
    reader = threading.Thread(target=lambda: result.put(stream.readline()), daemon=True)
    reader.start()
    return result.get(timeout=5)


try:
    if "OSC listening" not in read_line(listen.stdout):
        raise RuntimeError("OSC CLI listener failed to start")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
        peer.bind(("127.0.0.1", 0))
        source_port = peer.getsockname()[1]
        for packet in (b"\x00" * 8192, b"/skip\0\0\0,\0\0\0",
                       b"/rx\0,sTF\0\0\0\0hi\0\0"):
            peer.sendto(packet, ("127.0.0.1", port))
    output = read_line(listen.stdout)
    errors = read_line(listen.stderr)
    if f'RX 127.0.0.1:{source_port}  /rx s:"hi" T:true F:false' not in output:
        raise RuntimeError(output)
    if "Invalid OSC datagrams:" not in errors:
        raise RuntimeError(errors)
finally:
    listen.terminate()
    listen.communicate(timeout=5)

invalid = subprocess.run(
    [exe, "send", "", "8000", "/x"], capture_output=True, text=True, timeout=5,
)
if not invalid.returncode or "IPv4" not in invalid.stderr:
    raise RuntimeError(invalid.stderr)
