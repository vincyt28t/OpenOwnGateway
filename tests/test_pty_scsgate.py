#!/usr/bin/env python3
"""Automated Linux PTY integration test for scsgate.c + own_server.c + scs_translator.c."""

import os
import pty
import select
import subprocess
import sys
import threading
import time
from collections import deque
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_tcp_hmac import OwnConn, do_hmac_handshake


class PtyScsgateSim:
    def __init__(self) -> None:
        self.master_fd, self.slave_fd = pty.openpty()
        self.slave_path = os.ttyname(self.slave_fd)
        self.tx_packets: list[str] = []
        self.rx_queue: deque[str] = deque()
        self.stop_event = threading.Event()
        self.lock = threading.Lock()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def inject_rx(self, hex_payload: str) -> None:
        with self.lock:
            self.rx_queue.append(("full", hex_payload))

    def inject_rx_chunked(self, hex_payload: str, delay_s: float = 0.04) -> None:
        with self.lock:
            self.rx_queue.append((f"chunked:{delay_s}", hex_payload))

    def pop_tx(self) -> list[str]:
        with self.lock:
            out = list(self.tx_packets)
            self.tx_packets.clear()
            return out

    def _run(self) -> None:
        buf = bytearray()
        while not self.stop_event.is_set():
            r, _, _ = select.select([self.master_fd], [], [], 0.05)
            if not r:
                continue
            data = os.read(self.master_fd, 256)
            if not data:
                break
            buf.extend(data)
            while buf:
                if buf[0] != ord("@"):
                    del buf[0]
                    continue
                if len(buf) < 2:
                    break
                cmd = chr(buf[1])
                if buf[1] == 0x16:
                    del buf[:2]
                    continue
                if cmd == "b":
                    del buf[:2]
                    os.write(self.master_fd, b"k")
                    continue
                if cmd == "r":
                    del buf[:2]
                    with self.lock:
                        if self.rx_queue:
                            mode, pkt = self.rx_queue.popleft()
                            n_hex = f"{len(pkt) // 2:X}"
                            full = (n_hex + pkt).encode("ascii")
                            if mode.startswith("chunked") and len(full) > 4:
                                delay_s = float(mode.split(":", 1)[1]) if ":" in mode else 0.04
                                os.write(self.master_fd, full[:4])
                                time.sleep(delay_s)
                                os.write(self.master_fd, full[4:])
                            else:
                                os.write(self.master_fd, full)
                        else:
                            os.write(self.master_fd, b"0")
                    continue
                if cmd in ("M", "F", "Y"):
                    if len(buf) < 3:
                        break
                    del buf[:3]
                    os.write(self.master_fd, b"k")
                    continue
                if cmd == "W":
                    if len(buf) < 3:
                        break
                    n_bytes = int(chr(buf[2]), 16)
                    total_len = 3 + n_bytes * 2
                    if len(buf) < total_len:
                        break
                    pkt_str = bytes(buf[:total_len]).decode("ascii")
                    del buf[:total_len]
                    with self.lock:
                        self.tx_packets.append(pkt_str)
                    os.write(self.master_fd, b"k")
                    continue
                del buf[0]

    def close(self) -> None:
        if self.stop_event.is_set():
            return
        self.stop_event.set()
        self.thread.join(timeout=1.0)
        os.close(self.master_fd)
        os.close(self.slave_fd)


def main() -> int:
    gw = str(Path(__file__).resolve().parent.parent / "openowngateway")
    sim = PtyScsgateSim()
    pty_link = f"/tmp/scsgate_pty_link_{os.getpid()}"
    if os.path.lexists(pty_link):
        os.unlink(pty_link)
    os.symlink(sim.slave_path, pty_link)

    proc = subprocess.Popen(
        [gw, "-b", "127.0.0.1", "-p", "20011", "-P", "TestHmacF461", "-d", pty_link],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    time.sleep(0.4)
    try:
        # 1. Open two authenticated Monitor sessions (multi-monitor broadcast test)
        mon = OwnConn("127.0.0.1", 20011)
        assert do_hmac_handshake(mon, b"*99*1##", "TestHmacF461")
        mon2 = OwnConn("127.0.0.1", 20011)
        assert do_hmac_handshake(mon2, b"*99*1##", "TestHmacF461")

        # 2. Open authenticated Command session and verify real PTY SCSGate TX
        cmd = OwnConn("127.0.0.1", 20011)
        assert do_hmac_handshake(cmd, b"*99*0##", "TestHmacF461")

        cases = [
            (b"*0*40#1*1##", "@W401001C41"),
            (b"*0*42#3*1##", "@W401001C23"),
            (b"*0*43*1##", "@W401001CFF"),
            (b"*1*1*11##", "@W411001200"),
            (b"*1*22*11##", "@W41100122B"),
            (b"*1*1*11#4#01##", "@W8EC01000011001200"),
            (b"*#1*11*#12*300*80*60##", "@W8D11101420C2CD03C"),
            (b"*1*1*#4##", "@W4B5041200"),
            (b"*2*10#100#1*21##", "@W8D1210142090C0000"),
            (b"*3*0*10##", "@W49B0A1201"),
            (b"*#4*1*#14*0215*1##", "@W49001302B"),
            (b"*4*1101*#0##", "@W8D1000302C1110000"),
            (b"*9*1*1##", "@W4B0009A14"),
            (b"*15*01*11##", "@W4CD111401"),
            (b"*15*02#1*0512##", "@W4CD5C1022"),
            (b"*#18*51*113##", "@W8D1A10233001D0000"),
            (b"*#18*74#0*113##", "@W8D1B41233001D0000"),
            (b"*22*1#1*4#1##", "@W4A1018100"),
            (b"*25*13#0#5*11##", "@W4B1019540"),
            (b"*25*21#5*211##", "@W4B20B9005"),
            (b"*#1001*11*0##", "@W8D11101428C000100"),
            (b"*#1001*11*#90*5*1##", "@W8D11101428C010D05"),
        ]
        for own_pkt, exp_scs in cases:
            cmd.send(own_pkt)
            assert cmd.recv_frame() == "*#*1##"
            tx = sim.pop_tx()
            assert tx == [exp_scs], f"Expected {[exp_scs]}, got {tx}"
        assert mon.recv_frame(timeout=1.5) == "*#1001*11*0##"
        assert mon.recv_frame(timeout=1.5) == "*#1001*11*#90*5*1##"

        # 3. Inject SCS frames on PTY RX and verify Monitor receives OWN events
        sim.inject_rx("B8111201")
        assert mon.recv_frame(timeout=1.5) == "*1*0*11##"
        sim.inject_rx("B5013043")
        assert mon.recv_frame(timeout=1.5) == "*#4*1*0*0323##"
        sim.inject_rx("B8011704")
        assert mon.recv_frame(timeout=1.5) == "*0*4*01##"
        sim.inject_rx("CD021405")
        assert mon.recv_frame(timeout=1.5) == "*15*05*02##"
        sim.inject_rx("B0009A24")
        assert mon.recv_frame(timeout=1.5) == "*9*1*2##"
        sim.inject_rx("EC0100003B001200")
        assert mon.recv_frame(timeout=1.5) == "*1*1000#1*0311#4#01##"
        sim.inject_rx("B811122B")
        assert mon.recv_frame(timeout=1.5) == "*1*22*11##"
        sim.inject_rx("D1210144091441F0")
        assert mon.recv_frame(timeout=1.5) == "*#2*21*10*11*65*100*15##"
        sim.inject_rx_chunked("B8111200")
        assert mon.recv_frame(timeout=1.5) == "*1*1*11##"
        # Drain mon2 for the 9 injected events above
        for exp in ["*#1001*11*0##", "*#1001*11*#90*5*1##", "*1*0*11##", "*#4*1*0*0323##", "*0*4*01##", "*15*05*02##", "*9*1*2##", "*1*1000#1*0311#4#01##", "*1*22*11##", "*#2*21*10*11*65*100*15##", "*1*1*11##"]:
            assert mon2.recv_frame(timeout=1.5) == exp

        # 4. Partial-@r race test: interrupt in-flight chunked RX with a TCP command
        sim.inject_rx_chunked("B8121200", delay_s=0.07)
        time.sleep(0.025)
        cmd.send(b"*1*1*11##")
        assert cmd.recv_frame(timeout=1.5) == "*#*1##"
        assert sim.pop_tx() == ["@W411001201" if False else "@W411001200"]
        assert mon.recv_frame(timeout=1.5) == "*1*1*12##"
        assert mon2.recv_frame(timeout=1.5) == "*1*1*12##"

        # 5. Serial disconnect & reconnect E2E test
        sim2 = PtyScsgateSim()
        try:
            sim.close()
            os.unlink(pty_link)
            os.symlink(sim2.slave_path, pty_link)
            time.sleep(0.8)
            cmd.send(b"*1*0*11##")
            assert cmd.recv_frame(timeout=2.0) == "*#*1##"
            assert sim2.pop_tx() == ["@W411001201"]
            sim2.inject_rx("B8111201")
            assert mon.recv_frame(timeout=1.5) == "*1*0*11##"
            assert mon2.recv_frame(timeout=1.5) == "*1*0*11##"
        finally:
            sim2.close()

        cmd.close()
        mon.close()
        mon2.close()
        print("PTY_SCSGATE_E2E_OK!")
        return 0
    finally:
        proc.terminate()
        proc.wait(timeout=2)
        if os.path.lexists(pty_link):
            os.unlink(pty_link)
        sim.close()


if __name__ == "__main__":
    sys.exit(main())
