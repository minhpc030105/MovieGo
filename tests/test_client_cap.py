"""Live test of the client cap. Start the server with a SMALL cap, then run this:

    MOVIEGO_MAX_CLIENTS=5 ./server_out 8080     # or: ./server_out 8080 5
    python3 tests/test_client_cap.py --port 8080 --cap 5

The first <cap> connections must be served (an unknown command answers 3018); every extra
connection must get 3031 and be closed; when connections close, new ones are accepted again.
No database content is needed and nothing is modified.
"""
import argparse
import socket
import struct
import time


def recv_exact(peer, length):
    data = bytearray()
    while len(data) < length:
        chunk = peer.recv(length - len(data))
        if not chunk:
            raise ConnectionError("closed")
        data.extend(chunk)
    return bytes(data)


def ask(peer, text):
    data = text.encode()
    peer.sendall(struct.pack("!I", len(data)) + data)
    length, = struct.unpack("!I", recv_exact(peer, 4))
    return recv_exact(peer, length).decode()


def connect(host, port):
    return socket.create_connection((host, port), timeout=10)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--cap", type=int, required=True, help="the max_clients the server was started with (>0)")
    args = ap.parse_args()
    cap = args.cap

    served = []
    for _ in range(cap):
        peer = connect(args.host, args.port)
        assert ask(peer, "NOOP") == "3018", "a client under the cap must be served"
        served.append(peer)
    print(f"PASS first {cap} clients served")

    for i in range(3):
        extra = connect(args.host, args.port)
        reply = ask(extra, "NOOP")
        assert reply == "3031", f"client {cap + 1 + i} over the cap must get 3031, got {reply!r}"
        assert extra.recv(1) == b"", "refused client must be closed by the server"
        extra.close()
    print("PASS clients over the cap got 3031 and were closed")

    for peer in served[:2]:
        peer.close()
    time.sleep(1.5)                       # the server threads notice the close
    again = [connect(args.host, args.port) for _ in range(2)]
    for peer in again:
        assert ask(peer, "NOOP") == "3018", "freed slots must be reusable"
        peer.close()
    for peer in served[2:]:
        peer.close()
    print("PASS freed slots were reused\nALL CAP CHECKS PASSED")


if __name__ == "__main__":
    main()
