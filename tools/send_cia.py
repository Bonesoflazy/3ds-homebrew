"""Sends .cia files to a 3DS running CIA Receiver (apps/receiver), which installs them. Standard library only.

    python send_cia.py GAME.cia [MORE.cia ...] [--ip 192.168.1.20]

An app's `make send` runs this with its .cia; tools/send_cia.bat does it for files dropped on it.
Finding the 3DS: --ip, else a broadcast that CIA Receiver answers, else the address that worked last time
(remembered in tools/bin/receiver_ip.txt). The 3DS shows its address on its screen.
Protocol (see apps/receiver/source/main.c): "CIAR", version 1, name length, size (u64, little-endian), name, file;
then the 3DS answers one line, "OK ..." or "ERR ...".
"""
import os
import select
import socket
import struct
import sys
import time

PORT = 5055
HERE = os.path.dirname(os.path.abspath(__file__))
REMEMBER = os.path.join(HERE, "bin", "receiver_ip.txt")


def say(msg):
    print(msg, flush=True)


def find_3ds():
    """Broadcasts "ciarecv?" and returns the address of the first 3DS that answers, or None."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.settimeout(0.5)
    try:
        s.bind(("", 0))
        for _ in range(4):
            for target in ("255.255.255.255", "<broadcast>"):
                try:
                    s.sendto(b"ciarecv?", (target, PORT))
                except OSError:
                    pass
            end = time.time() + 0.5
            while time.time() < end:
                try:
                    data, (ip, _) = s.recvfrom(64)
                except socket.timeout:
                    break
                except OSError:
                    break
                if data.startswith(b"ciarecv!"):
                    return ip
    finally:
        s.close()
    return None


def remembered():
    try:
        with open(REMEMBER) as f:
            return f.read().strip() or None
    except OSError:
        return None


def remember(ip):
    try:
        os.makedirs(os.path.dirname(REMEMBER), exist_ok=True)
        with open(REMEMBER, "w") as f:
            f.write(ip + "\n")
    except OSError:
        pass


def read_answer(s, timeout):
    """The 3DS's one-line answer ("OK ..." or "ERR ..."), or "" if none came."""
    s.settimeout(timeout)
    answer = b""
    try:
        while not answer.endswith(b"\n"):
            part = s.recv(256)
            if not part:
                break
            answer += part
    except OSError:
        pass
    return answer.decode("utf-8", "replace").strip()


def send(ip, path):
    name = os.path.basename(path).encode("utf-8")[:200]
    size = os.path.getsize(path)
    with socket.create_connection((ip, PORT), timeout=5) as s:
        s.settimeout(30)
        s.sendall(b"CIAR" + bytes([1, len(name)]) + struct.pack("<Q", size) + name)
        sent, start, shown = 0, time.time(), 0.0
        with open(path, "rb") as f:
            while True:
                block = f.read(64 * 1024)
                if not block:
                    break
                try:
                    s.sendall(block)
                    if select.select([s], [], [], 0)[0]:     # the 3DS answered early: it refused the file
                        print(flush=True)
                        say(f"  the 3DS said: {read_answer(s, 3) or '(nothing - it closed the connection)'}")
                        return False
                except OSError:
                    # The 3DS stopped taking it: it says why before it closes the connection.
                    print(flush=True)
                    answer = read_answer(s, 3)
                    if answer:
                        say(f"  the 3DS said: {answer}")
                        return False
                    raise
                sent += len(block)
                now = time.time()
                if now - shown > 0.25 or sent == size:
                    shown = now
                    rate = sent / max(now - start, 0.001) / 1048576
                    print(f"\r  {os.path.basename(path)}: {sent * 100 // size:3d}%  "
                          f"{sent / 1048576:.1f} of {size / 1048576:.1f} MB  {rate:.2f} MB/s", end="", flush=True)
        print(flush=True)
        say("  installing...")
        answer = read_answer(s, 120)       # the last chunk and the install itself
    if answer.startswith("OK"):
        say(f"  installed on the 3DS ({time.time() - start:.1f} s). Start it from the HOME Menu.")
        return True
    say(f"  the 3DS said: {answer or '(nothing - it closed the connection)'}")
    return False


def main():
    args = sys.argv[1:]
    ip = None
    if "--ip" in args:
        i = args.index("--ip")
        if i + 1 >= len(args):
            say("--ip needs an address, like --ip 192.168.1.20")
            return 2
        ip = args[i + 1]
        del args[i:i + 2]
    files = [a for a in args if a.strip()]
    if not files:
        say(__doc__)
        return 2
    for f in files:
        if not os.path.isfile(f):
            say(f"no such file: {f}")
            return 2

    if not ip:
        say("looking for CIA Receiver on the network...")
        ip = find_3ds()
        if ip:
            say(f"found it at {ip}")
        else:
            ip = remembered()
            if ip:
                say(f"no answer to the broadcast; trying {ip} (it worked last time)")
    if not ip:
        say("Couldn't find the 3DS. Open CIA Receiver on it (same Wi-Fi as this PC), then try again,\n"
            "or give the address on its screen: --ip 192.168.x.x (make send IP=192.168.x.x)")
        return 1

    ok = True
    for f in files:
        say(f"sending {f} to {ip}")
        try:
            if send(ip, f):
                remember(ip)
            else:
                ok = False
        except OSError as e:
            say(f"  couldn't reach the 3DS at {ip}: {e}\n"
                "  Is CIA Receiver open and waiting? Same Wi-Fi network? (The address is on its screen.)")
            return 1
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
