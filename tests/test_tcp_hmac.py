#!/usr/bin/env python3
import hashlib
import os
import secrets
import socket
import subprocess
import sys
import tempfile
import time
from collections import deque
from pathlib import Path


def hex_to_digits(h: str) -> str:
    return "".join(f"{int(c, 16):02d}" for c in h.lower())


def digits_to_hex(d: str) -> str:
    return "".join(f"{int(d[i : i + 2]):x}" for i in range(0, len(d), 2))


class OwnConn:
    """Proper ##-delimited OpenWebNet frame reader handling split/coalesced TCP packets."""

    def __init__(self, host: str, port: int, timeout: float = 2.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self._buf = bytearray()
        self._q: deque[str] = deque()

    def close(self) -> None:
        self.sock.close()

    def send(self, data: bytes) -> None:
        self.sock.sendall(data)

    def recv_frame(self, timeout: float = 2.0) -> str:
        if self._q:
            return self._q.popleft()
        deadline = time.time() + timeout
        while time.time() < deadline:
            self.sock.settimeout(max(0.05, deadline - time.time()))
            try:
                chunk = self.sock.recv(512)
            except TimeoutError:
                break
            if not chunk:
                break
            self._buf.extend(chunk)
            while True:
                idx = self._buf.find(b"##")
                if idx == -1:
                    break
                fr = bytes(self._buf[: idx + 2]).decode("ascii")
                del self._buf[: idx + 2]
                self._q.append(fr)
            if self._q:
                return self._q.popleft()
        return ""


def do_hmac_handshake(conn: OwnConn, session_cmd: bytes, password: str) -> bool:
    if conn.recv_frame() != "*#*1##":
        return False
    conn.send(session_cmd)
    if conn.recv_frame() != "*98*2##":
        return False
    conn.send(b"*#*1##")
    ra_msg = conn.recv_frame()
    if not (ra_msg.startswith("*#") and ra_msg.endswith("##") and len(ra_msg) == 132):
        return False
    ra_hex = digits_to_hex(ra_msg[2:-2])
    rb_hex = secrets.token_hex(32)
    kab = hashlib.sha256(password.encode("utf-8")).hexdigest()
    c_dig = hashlib.sha256(f"{ra_hex}{rb_hex}736F70653E636F70653E{kab}".encode()).hexdigest()
    conn.send(f"*#{hex_to_digits(rb_hex)}*{hex_to_digits(c_dig)}##".encode())
    srv_msg = conn.recv_frame()
    exp_srv = f"*#{hex_to_digits(hashlib.sha256(f'{ra_hex}{rb_hex}{kab}'.encode()).hexdigest())}##"
    if srv_msg != exp_srv:
        return False
    conn.send(b"*#*1##")
    return conn.recv_frame() == "*#*1##"


def main() -> int:
    gw = str(Path(__file__).resolve().parent.parent / "openowngateway")

    # 1. Invalid CLI args & insecure file permission checks
    assert subprocess.run([gw, "-p", "70000", "--dry-run"], capture_output=True).returncode != 0
    assert subprocess.run([gw, "-p", "-1", "--dry-run"], capture_output=True).returncode != 0
    assert subprocess.run([gw, "-b", "0.0.0.0", "--dry-run"], capture_output=True).returncode != 0
    assert subprocess.run([gw, "-P", "bad!pwd", "--dry-run"], capture_output=True).returncode != 0
    assert subprocess.run([gw, "-P", "A" * 31, "--dry-run"], capture_output=True).returncode != 0

    with tempfile.NamedTemporaryFile("w", delete=False) as tf:
        tf.write("TestHmacF461\n")
        pwd_file = tf.name
    os.chmod(pwd_file, 0o644)
    assert subprocess.run([gw, "-F", pwd_file, "--dry-run"], capture_output=True).returncode != 0
    os.chmod(pwd_file, 0o600)

    # 2. Live TCP server using -F <pwd_file>
    p = subprocess.Popen(
        [gw, "-b", "127.0.0.1", "-p", "20010", "-F", pwd_file, "--dry-run"],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    time.sleep(0.3)
    try:
        # Unauthenticated command & malformed *99*1junk## must return NACK
        s0 = OwnConn("127.0.0.1", 20010)
        assert s0.recv_frame() == "*#*1##"
        s0.send(b"*1*1*11##")
        assert s0.recv_frame() == "*#*0##"
        s0.send(b"*99*1junk##")
        assert s0.recv_frame() == "*#*0##"
        s0.close()

        # Valid Command session (*99*0##) with F461 SHA-256 auth
        s = OwnConn("127.0.0.1", 20010)
        assert do_hmac_handshake(s, b"*99*0##", "TestHmacF461")

        # Fragmented TCP packet + F461 identification (*#1013**1## and *#13**15##)
        s.send(b"*#1013*")
        time.sleep(0.05)
        s.send(b"*1##")
        assert s.recv_frame() == "*#1013**1*134*15*5*0##"
        assert s.recv_frame() == "*#*1##"
        s.send(b"*#13**15##")
        assert s.recv_frame() == "*#13**15*250##"
        assert s.recv_frame() == "*#*1##"

        # Overlong WHAT, WHEN parameter, and non-0.5C step (21.1C) MUST return NACK
        s.send(b"*1*0000000000000000000000000000000001*11##")
        assert s.recv_frame() == "*#*0##"
        s.send(b"*1*1*11*05##")
        assert s.recv_frame() == "*#*0##"
        s.send(b"*#4*1*#14*0211*1##")
        assert s.recv_frame() == "*#*0##"
        s.close()

        # Monitor session (*99*1##) MUST be immutable and read-only:
        # trying *99*0## to elevate Monitor -> Command MUST fail with NACK!
        sm = OwnConn("127.0.0.1", 20010)
        assert do_hmac_handshake(sm, b"*99*1##", "TestHmacF461")
        sm.send(b"*99*0##")
        assert sm.recv_frame() == "*#*0##"
        sm.send(b"*1*1*11##")
        assert sm.recv_frame() == "*#*0##"
        sm.close()

        # Per-IP unauthenticated connection cap (MAX_UNAUTH_PER_IP = 4):
        # 5th incomplete handshake from same IP must be rejected without exhausting 32 slots
        stalled = []
        for _ in range(4):
            c = OwnConn("127.0.0.1", 20010)
            assert c.recv_frame() == "*#*1##"
            c.send(b"*99*0##")
            assert c.recv_frame() == "*98*2##"
            stalled.append(c)
        c5 = OwnConn("127.0.0.1", 20010)
        assert c5.recv_frame(timeout=0.5) == ""
        c5.close()
        for c in stalled:
            c.close()

        # 3 consecutive failed auth attempts from IP trigger 60s lockout
        for _ in range(3):
            sf = OwnConn("127.0.0.1", 20010)
            assert not do_hmac_handshake(sf, b"*99*0##", "WrongPwd123")
            sf.close()

        sl = OwnConn("127.0.0.1", 20010)
        assert sl.recv_frame() == "*#*1##"
        sl.send(b"*99*0##")
        assert sl.recv_frame() == "*#*0##"  # Locked out!
        sl.close()

        # Check NUL-byte password file rejection (-F)
        nul_fd, nul_file = tempfile.mkstemp(prefix="own_nul_")
        os.write(nul_fd, b"abc\x00def\n")
        os.close(nul_fd)
        os.chmod(nul_file, 0o600)
        try:
            r_nul = subprocess.run(
                ["./openowngateway", "-p", "20011", "-F", nul_file],
                capture_output=True, text=True, timeout=2
            )
            assert r_nul.returncode != 0
        finally:
            Path(nul_file).unlink(missing_ok=True)

        print("LIVE_TCP_HMAC_AND_HARDENING_OK!")
        return 0
    finally:
        p.terminate()
        p.wait(timeout=2)
        Path(pwd_file).unlink(missing_ok=True)


if __name__ == "__main__":
    sys.exit(main())
