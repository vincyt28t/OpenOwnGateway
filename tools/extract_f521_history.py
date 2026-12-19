#!/usr/bin/env python3
"""
Extract historical energy data from a BTicino F521 (WHO=18) via OpenWebNet TCP
starting from September 2021 and store everything in a SQLite database (plus
optional .sql dump).

Note on BTicino F521 / OpenWebNet protocol limits:
- Internal memory:
  * Hourly cumulative energy: last 12 months
  * Daily cumulative energy: last 2 years
  * Monthly cumulative energy: last 12 years
- OpenWebNet frames address month (1..12) and day (1..31) without a year field.
  This script iterates from --start (default: 2021-09) to today, tracks the
  requested (year, month, day) alongside every raw response, and also queries
  unique (month, day) / (month) buckets cleanly without flooding the SCS bus.

Example:
  python3 extract_f521_history.py --host 192.168.1.207 --port 20000 --where 52 \
      --password "YOUR_PWD" --db f521_history.db --export-sql f521_history.sql
"""

from __future__ import annotations

import argparse
import calendar
import datetime as dt
import hashlib
import os
import queue
import re
import socket
import sqlite3
import sys
import threading
import time
from typing import List, Optional, Tuple

ACK = "*#*1##"
NACK = "*#*0##"


def hex_to_digits(hx: str) -> str:
    return "".join(f"{int(ch, 16):02d}" for ch in hx)


def digits_to_hex(digits: str) -> str:
    if len(digits) % 2 != 0:
        raise ValueError("Invalid OWN digit string length")
    out = []
    for i in range(0, len(digits), 2):
        v = int(digits[i : i + 2], 10)
        if not (0 <= v <= 15):
            raise ValueError(f"Invalid OWN nibble value: {v}")
        out.append(f"{v:x}")
    return "".join(out)


def rotr32(x: int, n: int) -> int:
    x &= 0xFFFFFFFF
    return ((x >> n) | (x << (32 - n))) & 0xFFFFFFFF


def open_calc_pass(password: str, nonce_frame: str) -> str:
    num2 = int(password, 10) & 0xFFFFFFFF
    nonce = nonce_frame[2:-2]
    num1 = 0
    flag = True
    for ch in nonce:
        if ch != "0" and flag:
            num1 = num2
            flag = False
        if ch == "1":
            num1 = rotr32(num1, 7)
        elif ch == "2":
            num1 = rotr32(num1, 4)
        elif ch == "3":
            num1 = rotr32(num1, 3)
        elif ch == "4":
            num1 = rotr32(num1, 1)
        elif ch == "5":
            num1 = rotr32(num1, 5)
        elif ch == "6":
            num1 = rotr32(num1, 12)
        elif ch == "7":
            num1 = rotr32(num1, 16)
        elif ch == "8":
            num1 = rotr32(num1, 21)
        elif ch == "9":
            num1 = rotr32(num1, 24)
        elif ch == "0" and not flag:
            num1 = (~num1) & 0xFFFFFFFF
    return f"*#{num1}##"


class OwnSession:
    def __init__(self, host: str, port: int, mode: str, password: str = "", timeout: float = 5.0):
        self.host = host
        self.port = port
        self.mode = mode  # "cmd" (*99*9##) or "mon" (*99*1##)
        self.password = password
        self.timeout = timeout
        self.sock: Optional[socket.socket] = None
        self._buf = ""

    def connect(self) -> None:
        self.sock = socket.create_connection((self.host, self.port), timeout=self.timeout)
        self.sock.settimeout(self.timeout)
        greeting = self.read_frame()
        if greeting != ACK:
            raise RuntimeError(f"[{self.mode}] Unexpected greeting: {greeting!r}")
        sess_frame = "*99*1##" if self.mode == "mon" else "*99*9##"
        self.send_frame(sess_frame)
        resp = self.read_frame()
        if resp == ACK:
            return
        if resp == "*98*2##":
            if not self.password:
                raise RuntimeError(f"[{self.mode}] Gateway requires HMAC password (*98*2##)")
            self.send_frame(ACK)
            ra_frame = self.read_frame()
            if not (len(ra_frame) == 132 and ra_frame.startswith("*#") and ra_frame.endswith("##")):
                raise RuntimeError(f"[{self.mode}] Invalid HMAC Ra frame: {ra_frame!r}")
            ra_hex = digits_to_hex(ra_frame[2:-2])
            rb_hex = os.urandom(32).hex()
            kab_hex = hashlib.sha256(self.password.encode("utf-8")).hexdigest()
            digest_hex = hashlib.sha256(
                f"{ra_hex}{rb_hex}736F70653E636F70653E{kab_hex}".encode("ascii")
            ).hexdigest()
            self.send_frame(f"*#{hex_to_digits(rb_hex)}*{hex_to_digits(digest_hex)}##")
            srv_proof = self.read_frame()
            if srv_proof.startswith("*#") and srv_proof not in (ACK, NACK):
                self.send_frame(ACK)
                # Official BTicino gateways finish HMAC auth immediately after
                # client ACK (no extra trailing ACK frame is sent).
            elif srv_proof != ACK:
                raise RuntimeError(f"[{self.mode}] HMAC auth failed: {srv_proof!r}")
            return
        if resp.startswith("*#") and resp not in (ACK, NACK):
            if not self.password:
                raise RuntimeError(f"[{self.mode}] Gateway requires numeric OPEN password")
            self.send_frame(open_calc_pass(self.password, resp))
            final = self.read_frame()
            if final != ACK:
                raise RuntimeError(f"[{self.mode}] OPEN calcPass auth failed: {final!r}")
            return
        raise RuntimeError(f"[{self.mode}] Session rejected: {resp!r}")

    def send_frame(self, frame: str) -> None:
        if not self.sock:
            raise RuntimeError("Socket not connected")
        self.sock.sendall(frame.encode("ascii"))

    def read_frame(self, timeout: Optional[float] = None) -> str:
        if not self.sock:
            raise RuntimeError("Socket not connected")
        if timeout is not None:
            self.sock.settimeout(timeout)
        while True:
            idx = self._buf.find("##")
            if idx != -1:
                raw = self._buf[: idx + 2]
                self._buf = self._buf[idx + 2 :]
                star = raw.find("*")
                if star != -1:
                    return raw[star:]
                continue
            chunk = self.sock.recv(4096)
            if not chunk:
                raise EOFError("Connection closed by gateway")
            self._buf += chunk.decode("ascii", errors="ignore")

    def close(self) -> None:
        if self.sock:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None


def init_db(db_path: str) -> sqlite3.Connection:
    conn = sqlite3.connect(db_path)
    conn.execute("PRAGMA journal_mode=WAL;")
    conn.executescript(
        """
        CREATE TABLE IF NOT EXISTS f521_raw_frames (
            id                  INTEGER PRIMARY KEY AUTOINCREMENT,
            queried_at          TEXT NOT NULL,
            where_addr          TEXT NOT NULL,
            granularity         TEXT NOT NULL,
            requested_year      INTEGER,
            requested_month     INTEGER,
            requested_day       INTEGER,
            query_frame         TEXT NOT NULL,
            response_frame      TEXT NOT NULL,
            dim                 TEXT,
            val1                TEXT,
            val2                TEXT,
            val3                TEXT,
            val4                TEXT,
            extra_vals          TEXT
        );

        CREATE TABLE IF NOT EXISTS f521_measurements (
            id                  INTEGER PRIMARY KEY AUTOINCREMENT,
            where_addr          TEXT NOT NULL,
            granularity         TEXT NOT NULL,
            dim                 TEXT NOT NULL,
            year_ref            INTEGER,
            month               INTEGER,
            day                 INTEGER,
            hour                INTEGER,
            value_wh            INTEGER,
            source_frame        TEXT NOT NULL,
            updated_at          TEXT NOT NULL,
            UNIQUE(where_addr, granularity, dim, year_ref, month, day, hour)
        );

        CREATE TABLE IF NOT EXISTS f521_query_log (
            query_frame         TEXT PRIMARY KEY,
            granularity         TEXT NOT NULL,
            requested_year      INTEGER,
            requested_month     INTEGER,
            requested_day       INTEGER,
            status              TEXT NOT NULL,
            response_count      INTEGER NOT NULL DEFAULT 0,
            queried_at          TEXT NOT NULL
        );

        CREATE INDEX IF NOT EXISTS idx_raw_where_dim ON f521_raw_frames(where_addr, dim);
        CREATE INDEX IF NOT EXISTS idx_meas_date ON f521_measurements(where_addr, granularity, year_ref, month, day);
        """
    )
    conn.commit()
    return conn


DIM_RE = re.compile(r"^\*#18\*([^*]+)\*([^*]+)(?:\*(.*))?##$")


def parse_who18_dim(frame: str) -> Optional[Tuple[str, str, List[str]]]:
    m = DIM_RE.match(frame.strip())
    if not m:
        return None
    where_s = m.group(1)
    dim_s = m.group(2)
    rest = m.group(3)
    vals = rest.split("*") if rest is not None and rest != "" else []
    return where_s, dim_s, vals


def parse_start_ym(s: str) -> Tuple[int, int]:
    m = re.match(r"^(\d{4})-(\d{2})$", s.strip())
    if not m:
        raise argparse.ArgumentTypeError("Use YYYY-MM format (e.g. 2021-09)")
    y, mo = int(m.group(1)), int(m.group(2))
    if not (1 <= mo <= 12):
        raise argparse.ArgumentTypeError("Month must be 01..12")
    return y, mo


def iter_months(start_ym: Tuple[int, int], end_date: dt.date) -> List[Tuple[int, int]]:
    y, m = start_ym
    out = []
    while (y, m) <= (end_date.year, end_date.month):
        out.append((y, m))
        if m == 12:
            y += 1
            m = 1
        else:
            m += 1
    return out


def build_queries(
    where: str,
    start_ym: Tuple[int, int],
    end_date: dt.date,
    include_daily_full: bool,
    include_hourly_months: int,
    include_legacy_cmds: bool,
) -> List[Tuple[str, str, Optional[int], Optional[int], Optional[int]]]:
    """Exact WHO_18.pdf queries matching F521 internal memory:
    1. Live snapshot: *#18*W*113/51/53/54##
    2. Monthly (2021-09 -> today, with 2-digit year YY): *#18*W*52#<YY>#<M>## (WHO_18.pdf §5.2.20)
    3. Daily (2 years: current year + previous year): *18*59#<M>*W## (513) & *18*510#<M>*W## (514) (§5.1.5-5.1.6)
    4. Hourly (last 12 months): *#18*W*511#<M>#<D>## (§5.2.17) [optional *18*57#<M>#<D>*W##]
    """
    del include_daily_full
    queries: List[Tuple[str, str, Optional[int], Optional[int], Optional[int]]] = []

    # 1. Live snapshot counters
    for dim in (113, 51, 53, 54):
        queries.append((f"*#18*{where}*{dim}##", "live", end_date.year, end_date.month, end_date.day))

    months = iter_months(start_ym, end_date)

    # 2. Monthly with 2-digit year YY (WHO_18.pdf §5.2.20)
    for y, m in months:
        yy = y % 100
        queries.append((f"*#18*{where}*52#{yy:02d}#{m}##", "monthly", y, m, None))

    # 3. Daily: current year (WHAT=59 -> DIM=513) and previous year (WHAT=510 -> DIM=514)
    for m in range(1, 13):
        queries.append((f"*18*510#{m}*{where}##", "daily_prev_year", end_date.year - 1, m, None))
    for m in range(1, end_date.month + 1):
        queries.append((f"*18*59#{m}*{where}##", "daily_curr_year", end_date.year, m, None))

    # 4. Hourly: last 12 months (*#18*W*511#<M>#<D>##)
    hourly_months = months[-max(1, include_hourly_months) :]
    for y, m in hourly_months:
        last_day = calendar.monthrange(y, m)[1]
        if (y, m) == (end_date.year, end_date.month):
            last_day = min(last_day, end_date.day)
        for d in range(1, last_day + 1):
            queries.append((f"*#18*{where}*511#{m}#{d}##", "hourly", y, m, d))
            if include_legacy_cmds:
                queries.append((f"*18*57#{m}#{d}*{where}##", "hourly_cmd", y, m, d))

    return queries


def store_response(
    conn: sqlite3.Connection,
    where: str,
    granularity: str,
    req_year: Optional[int],
    req_month: Optional[int],
    req_day: Optional[int],
    query_frame: str,
    resp_frame: str,
) -> None:
    now_iso = dt.datetime.now(dt.timezone.utc).isoformat(timespec="seconds")
    parsed = parse_who18_dim(resp_frame)
    dim_s = None
    vals: List[str] = []
    if parsed:
        _, dim_s, vals = parsed
    v1 = vals[0] if len(vals) > 0 else None
    v2 = vals[1] if len(vals) > 1 else None
    v3 = vals[2] if len(vals) > 2 else None
    v4 = vals[3] if len(vals) > 3 else None
    extra = "*".join(vals[4:]) if len(vals) > 4 else None

    conn.execute(
        """
        INSERT INTO f521_raw_frames
        (queried_at, where_addr, granularity, requested_year, requested_month, requested_day,
         query_frame, response_frame, dim, val1, val2, val3, val4, extra_vals)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        """,
        (now_iso, where, granularity, req_year, req_month, req_day, query_frame, resp_frame, dim_s, v1, v2, v3, v4, extra),
    )

    # Save structured integer measurement according to WHO_18.pdf response formats
    if dim_s:
        m52 = re.fullmatch(r"52#(\d+)#(\d+)", dim_s)
        m513 = re.fullmatch(r"(513|514)#(\d+)", dim_s)
        m511 = re.fullmatch(r"511#(\d+)#(\d+)", dim_s)
        if m52 and v1 is not None and re.fullmatch(r"\d+", v1):
            yr = 2000 + int(m52.group(1))
            mo = int(m52.group(2))
            conn.execute(
                """
                INSERT INTO f521_measurements
                (where_addr, granularity, dim, year_ref, month, day, hour, value_wh, source_frame, updated_at)
                VALUES (?, 'monthly', '52', ?, ?, -1, -1, ?, ?, ?)
                ON CONFLICT(where_addr, granularity, dim, year_ref, month, day, hour)
                DO UPDATE SET value_wh=excluded.value_wh, source_frame=excluded.source_frame, updated_at=excluded.updated_at
                """,
                (where, yr, mo, int(v1), resp_frame, now_iso),
            )
            return
        if m513 and v1 is not None and v2 is not None and re.fullmatch(r"\d+", v1) and re.fullmatch(r"\d+", v2):
            base_dim = m513.group(1)
            mo = int(m513.group(2))
            dy = int(v1)
            yr = dt.date.today().year if base_dim == "513" else dt.date.today().year - 1
            conn.execute(
                """
                INSERT INTO f521_measurements
                (where_addr, granularity, dim, year_ref, month, day, hour, value_wh, source_frame, updated_at)
                VALUES (?, 'daily', ?, ?, ?, ?, -1, ?, ?, ?)
                ON CONFLICT(where_addr, granularity, dim, year_ref, month, day, hour)
                DO UPDATE SET value_wh=excluded.value_wh, source_frame=excluded.source_frame, updated_at=excluded.updated_at
                """,
                (where, base_dim, yr, mo, dy, int(v2), resp_frame, now_iso),
            )
            return
        if m511 and v1 is not None and v2 is not None and re.fullmatch(r"\d+", v1) and re.fullmatch(r"\d+", v2):
            mo = int(m511.group(1))
            dy = int(m511.group(2))
            tag = int(v1)
            gr = "daily_total" if tag == 25 else "hourly"
            hr = -1 if tag == 25 else tag
            conn.execute(
                """
                INSERT INTO f521_measurements
                (where_addr, granularity, dim, year_ref, month, day, hour, value_wh, source_frame, updated_at)
                VALUES (?, ?, '511', ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(where_addr, granularity, dim, year_ref, month, day, hour)
                DO UPDATE SET value_wh=excluded.value_wh, source_frame=excluded.source_frame, updated_at=excluded.updated_at
                """,
                (where, gr, req_year, mo, dy, hr, int(v2), resp_frame, now_iso),
            )
            return
        if v1 is not None and re.fullmatch(r"\d+", v1):
            conn.execute(
                """
                INSERT INTO f521_measurements
                (where_addr, granularity, dim, year_ref, month, day, hour, value_wh, source_frame, updated_at)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(where_addr, granularity, dim, year_ref, month, day, hour)
                DO UPDATE SET value_wh=excluded.value_wh, source_frame=excluded.source_frame, updated_at=excluded.updated_at
                """,
                (where, granularity, dim_s, req_year, req_month, req_day, -1, int(v1), resp_frame, now_iso),
            )


def export_sql_dump(conn: sqlite3.Connection, sql_path: str) -> None:
    with open(sql_path, "w", encoding="utf-8") as fh:
        for line in conn.iterdump():
            fh.write(f"{line}\n")


def query_done(gran: str, rm: Optional[int], rd: Optional[int], collected: List[str]) -> bool:
    """Returns True as soon as the expected final frame for this query has arrived."""
    if not collected:
        return False
    if gran == "live" or gran == "monthly":
        return True
    if gran == "hourly" and rm is not None and rd is not None:
        marker = f"*511#{rm}#{rd}*25*"
        return any(marker in f for f in collected)
    if gran == "daily_curr_year" and rm is not None:
        pfx = f"*513#{rm}*"
        return any(pfx in f and (f"*31*" in f or f"*30*" in f) for f in collected)
    if gran == "daily_prev_year" and rm is not None:
        pfx = f"*514#{rm}*"
        return any(pfx in f and (f"*31*" in f or f"*30*" in f) for f in collected)
    return False


def main() -> int:
    ap = argparse.ArgumentParser(description="Extract BTicino F521 (WHO=18) history into SQLite/SQL")
    ap.add_argument("--host", required=True, help="OpenWebNet gateway IP (e.g. OpenOwnGateway or BTicino GW)")
    ap.add_argument("--port", type=int, default=20000, help="OpenWebNet TCP port (default: 20000)")
    ap.add_argument("--password", default="", help="OpenWebNet password (HMAC or numeric OPEN, optional)")
    ap.add_argument("--where", default="52", help="F521 WHO=18 WHERE address (default: 52)")
    ap.add_argument("--start", type=parse_start_ym, default=(2021, 9), help="Start month YYYY-MM (default: 2021-09)")
    ap.add_argument("--db", default="f521_history.db", help="Output SQLite DB path (default: f521_history.db)")
    ap.add_argument("--export-sql", default="", help="Optional path to export full .sql dump")
    ap.add_argument("--delay", type=float, default=0.1, help="Pause between queries after completion (default: 0.1)")
    ap.add_argument("--resp-timeout", type=float, default=3.5, help="Max wait for a query's final frame (default: 3.5)")
    ap.add_argument("--hourly-months", type=int, default=12, help="Months of hourly queries (default: 12)")
    ap.add_argument("--full-since-2021", action="store_true", help="Iterate every calendar day from --start to today")
    ap.add_argument("--include-legacy-cmds", action="store_true", help="Also send *18*57#<M>#<D>*WHERE## commands")
    ap.add_argument("--resume", action="store_true", help="Skip queries already logged as 'ok' in f521_query_log")
    ap.add_argument("--dry-run", action="store_true", help="Print planned queries without connecting")
    args = ap.parse_args()

    today = dt.date.today()
    queries = build_queries(
        where=args.where,
        start_ym=args.start,
        end_date=today,
        include_daily_full=args.full_since_2021,
        include_hourly_months=args.hourly_months,
        include_legacy_cmds=args.include_legacy_cmds,
    )

    if args.dry_run:
        print(f"Planned {len(queries)} queries for WHO=18 WHERE={args.where} (start={args.start[0]:04d}-{args.start[1]:02d}, end={today.isoformat()})")
        for q in queries[:15]:
            print(" ", q)
        if len(queries) > 15:
            print(f"  ... ({len(queries) - 15} more)")
        return 0

    conn = init_db(args.db)
    already_ok = set()
    if args.resume:
        already_ok = {row[0] for row in conn.execute("SELECT query_frame FROM f521_query_log WHERE status='ok'")}

    mon_q: "queue.Queue[str]" = queue.Queue()
    stop_evt = threading.Event()

    mon = OwnSession(args.host, args.port, "mon", args.password, timeout=5.0)
    cmd = OwnSession(args.host, args.port, "cmd", args.password, timeout=5.0)
    print(f"Connecting to {args.host}:{args.port} (monitor + command sessions)...")
    mon.connect()
    cmd.connect()

    def mon_reader() -> None:
        while not stop_evt.is_set():
            try:
                f = mon.read_frame(timeout=0.5)
                if f.startswith(f"*#18*{args.where}*"):
                    mon_q.put(f)
            except socket.timeout:
                continue
            except Exception:
                break

    th = threading.Thread(target=mon_reader, daemon=True)
    th.start()

    total_resp = 0
    try:
        for idx, (qframe, gran, ry, rm, rd) in enumerate(queries, start=1):
            if qframe in already_ok:
                continue

            # Persist any late frames already in mon_q instead of discarding them
            while not mon_q.empty():
                try:
                    late = mon_q.get_nowait()
                    store_response(conn, args.where, gran, ry, rm, rd, "(late)", late)
                    total_resp += 1
                except queue.Empty:
                    break

            collected: List[str] = []
            cmd_status = "ok"
            try:
                cmd.send_frame(qframe)
                deadline = time.monotonic() + args.resp_timeout
                while time.monotonic() < deadline:
                    try:
                        rf = cmd.read_frame(timeout=max(0.05, min(0.3, deadline - time.monotonic())))
                        if rf == ACK:
                            break
                        if rf == NACK:
                            cmd_status = "nack"
                            break
                        if rf.startswith(f"*#18*{args.where}*"):
                            collected.append(rf)
                    except socket.timeout:
                        break

                # Wait ONLY until the expected final frame arrives (or resp_timeout expires)
                if cmd_status == "ok":
                    while time.monotonic() < deadline and not query_done(gran, rm, rd, collected):
                        try:
                            mf = mon_q.get(timeout=max(0.05, min(0.25, deadline - time.monotonic())))
                            # Ignore unrelated power events (*113*) when counting query replies
                            if f"*#18*{args.where}*113*" in mf and gran != "live":
                                store_response(conn, args.where, "live", today.year, today.month, today.day, "(spontaneous)", mf)
                                total_resp += 1
                                continue
                            collected.append(mf)
                        except queue.Empty:
                            continue
            except Exception as exc:
                cmd_status = f"error:{exc}"

            if cmd_status == "ok" and not collected:
                cmd_status = "timeout"

            for rf in collected:
                store_response(conn, args.where, gran, ry, rm, rd, qframe, rf)
                total_resp += 1

            now_iso = dt.datetime.now(dt.timezone.utc).isoformat(timespec="seconds")
            conn.execute(
                """
                INSERT INTO f521_query_log
                (query_frame, granularity, requested_year, requested_month, requested_day, status, response_count, queried_at)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(query_frame) DO UPDATE SET
                    status=excluded.status,
                    response_count=excluded.response_count,
                    queried_at=excluded.queried_at
                """,
                (qframe, gran, ry, rm, rd, cmd_status, len(collected), now_iso),
            )
            conn.commit()
            print(f"[{idx}/{len(queries)}] {qframe:28s} -> {cmd_status:8s} ({len(collected)} replies)")
            if args.delay > 0:
                time.sleep(args.delay)
    finally:
        stop_evt.set()
        cmd.close()
        mon.close()

    if args.export_sql:
        export_sql_dump(conn, args.export_sql)
        print(f"Exported SQL dump to {args.export_sql}")

    conn.close()
    print(f"Done. Stored {total_resp} responses in {args.db}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
