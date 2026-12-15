#!/usr/bin/env python3
"""E2E test for YAML configuration + HomeTouch 3488 HTTPS/WSS server."""
import base64
import hashlib
import json
import os
import socket
import ssl
import struct
import subprocess
import tempfile
import time
import urllib.error
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "openowngateway")


def ws_connect(host, port, path):
    ctx = ssl._create_unverified_context()
    raw = socket.create_connection((host, port), timeout=5)
    sock = ctx.wrap_socket(raw, server_hostname=host)
    key = base64.b64encode(os.urandom(16)).decode("ascii")
    req = (
        f"GET {path} HTTP/1.1\r\n"
        f"Host: {host}:{port}\r\n"
        f"Upgrade: websocket\r\n"
        f"Connection: Upgrade\r\n"
        f"Sec-WebSocket-Key: {key}\r\n"
        f"Sec-WebSocket-Version: 13\r\n\r\n"
    )
    sock.sendall(req.encode("ascii"))
    buf = b""
    while b"\r\n\r\n" not in buf:
        chunk = sock.recv(4096)
        if not chunk:
            raise RuntimeError("EOF during WS handshake")
        buf += chunk
    head, rest = buf.split(b"\r\n\r\n", 1)
    assert b"101 Switching Protocols" in head, f"Bad WS handshake: {head}"
    return sock, bytearray(rest)


def recv_exact(sock, buf, n):
    while len(buf) < n:
        chunk = sock.recv(4096)
        if not chunk:
            raise EOFError("WS closed")
        buf.extend(chunk)
    out = bytes(buf[:n])
    del buf[:n]
    return out


def ws_recv(sock, buf):
    b1, b2 = recv_exact(sock, buf, 2)
    opcode = b1 & 0x0F
    length = b2 & 0x7F
    if length == 126:
        length = struct.unpack("!H", recv_exact(sock, buf, 2))[0]
    elif length == 127:
        length = struct.unpack("!Q", recv_exact(sock, buf, 8))[0]
    payload = recv_exact(sock, buf, length)
    assert opcode == 0x1, f"Unexpected WS opcode {opcode}"
    return json.loads(payload.decode("utf-8"))


def ws_send(sock, obj):
    data = json.dumps(obj).encode("utf-8")
    mask = os.urandom(4)
    hdr = bytearray([0x81])
    n = len(data)
    if n < 126:
        hdr.append(0x80 | n)
    else:
        hdr.append(0x80 | 126)
        hdr.extend(struct.pack("!H", n))
    hdr.extend(mask)
    masked = bytes(data[i] ^ mask[i % 4] for i in range(n))
    sock.sendall(bytes(hdr) + masked)


def https_post(port, method, params, salted_hash=None):
    ctx = ssl._create_unverified_context()
    hdrs = {"Content-Type": "application/json"}
    if salted_hash:
        hdrs["salted_hash"] = salted_hash
    body = json.dumps({"jsonrpc": "2.0", "id": "1", "method": method, "params": params}).encode("utf-8")
    req = urllib.request.Request(f"https://127.0.0.1:{port}/services", data=body, headers=hdrs)
    with urllib.request.urlopen(req, context=ctx, timeout=5) as resp:
        return json.loads(resp.read().decode("utf-8"))


def main():
    own_port = 20185
    ht_port = 18085
    installer_code = "12345678"

    yaml_text = f"""
gateway:
  bind: "127.0.0.1"
  port: {own_port}
  dry_run: true
  verbose: false

hometouch:
  enabled: true
  port: {ht_port}
  installer_code: "{installer_code}"
  device_id: "000139c1"
  firmware_version: "3.87.13"
  mdns: false
  floors:
    - name: "Home"
      rooms:
        - name: "Sala"
          devices:
            - name: "Faretti Sala"
              device: "light"
              type: "Light Dimmer"
              address: "01"
            - name: "Led Sala"
              device: "light"
              type: "Light ON/OFF"
              address: "02"
            - name: "Termostato Sala"
              device: "thermostat"
              type: "ThermostatStandAlone"
              address: "10"
            - name: "Tapparella"
              device: "automation"
              type: "Shutter"
              address: "0014"
            - name: "Alexa Sala"
              device: "player"
              type: "Player"
              ha_entity: "media_player.alexa_sala"
  scenes:
    - id: "11"
      name: "Cinema HA"
      own_cmd: "*15*01*11##"

  alarm:
    enabled: true
    pin: "1234"
    central_unit:
      name: "Jablotron 100"
    partitions:
      - name: "Totale"
        ha_entity: "alarm_control_panel.scenari_allarme_totale"
    sensors:
      - name: "Porta Blindata"
        ha_entity: "binary_sensor.sala_porta_blindata_pn2_door"
"""
    with tempfile.NamedTemporaryFile("w", suffix=".yaml", delete=False) as tf:
        tf.write(yaml_text)
        cfg_path = tf.name

    proc = subprocess.Popen(
        [BIN, "-c", cfg_path],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    try:
        # Wait for servers to listen
        for _ in range(50):
            try:
                s = socket.create_connection(("127.0.0.1", ht_port), timeout=0.5)
                s.close()
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise RuntimeError("Gateway failed to start")

        # OpenWebNet Monitor session to observe commands triggered from HomeTouch
        mon = socket.create_connection(("127.0.0.1", own_port), timeout=5)
        assert mon.recv(64) == b"*#*1##"
        mon.sendall(b"*99*1##")
        assert mon.recv(64) == b"*#*1##"
        mon.settimeout(2.0)

        # 1. WSS /bteliot/ws auth
        ws, ws_buf = ws_connect("127.0.0.1", ht_port, "/bteliot/ws")
        on_salt = ws_recv(ws, ws_buf)
        assert on_salt["method"] == "gateway.onSalt"
        salt = on_salt["params"][0]["salt"]
        ws_key = hashlib.sha256((installer_code + salt).encode("utf-8")).hexdigest()
        ws_send(ws, {"jsonrpc": "2.0", "id": "2", "method": "gateway.setAuth", "params": [{"key": ws_key}]})
        auth_resp = ws_recv(ws, ws_buf)
        assert auth_resp["result"] is True, f"WSS auth failed: {auth_resp}"

        # 2. HTTPS unauthenticated getInfo & 401 check
        info = https_post(ht_port, "gateway.getInfo", [])
        assert info["result"]["deviceId"] == "000139c1"
        assert info["result"]["firmwareVersion"] == "3.87.13"

        try:
            https_post(ht_port, "gateway.getConfiguration", [])
            raise AssertionError("Expected 401 Unauthorized")
        except urllib.error.HTTPError as e:
            assert e.code == 401

        # 3. Authenticated bootstrap
        def get_h():
            s = https_post(ht_port, "gateway.getSalt", [])["result"]["salt"]
            return hashlib.sha256((installer_code + s).encode("utf-8")).hexdigest()

        cfg = https_post(ht_port, "gateway.getConfiguration", [], get_h())
        fr = https_post(ht_port, "gateway.getFloorsRoomsConfiguration", [], get_h())
        topo = https_post(ht_port, "plant.getTopology", {}, get_h())
        assert len(fr["result"]["modules"]) == 2
        assert len(cfg["result"]["modules"]) >= 5

        mods = topo["result"]["plant"]["floors"][0]["ambients"][0]["modules"]
        id_by_name = {m["name"]: m["id"] for m in mods}
        assert "Faretti Sala" in id_by_name
        assert "Led Sala" in id_by_name
        assert "Termostato Sala" in id_by_name
        assert "Tapparella" in id_by_name

        # 4. Control devices & verify state + OWN monitor + WSS push
        def recv_obj(sys_n, mid):
            return [{"version": "1.0", "receiver": {"addressType": "addressLocation", "system": sys_n, "plant": {"id": "000139c1", "module": {"id": mid}}}}]

        https_post(ht_port, "light.setStatus", [{"version": "1.0", "status": "on", "receiver": recv_obj("light", id_by_name["Led Sala"])[0]["receiver"]}], get_h())
        ls = https_post(ht_port, "light.getSync", recv_obj("light", id_by_name["Led Sala"]), get_h())
        assert "result" in ls, f"light.getSync failed: {ls}"
        assert ls["result"]["modules"][0]["status"] == "on"
        assert ws_recv(ws, ws_buf)["method"] == "light.onSync"

        https_post(ht_port, "light.setLevel", [{"version": "1.0", "level": 70, "receiver": recv_obj("light", id_by_name["Faretti Sala"])[0]["receiver"]}], get_h())
        assert ws_recv(ws, ws_buf)["method"] == "light.onSync"

        https_post(ht_port, "automation.setAction", [{"version": "1.0", "action": "up", "receiver": recv_obj("automation", id_by_name["Tapparella"])[0]["receiver"]}], get_h())
        assert ws_recv(ws, ws_buf)["method"] == "automation.onAction"

        https_post(ht_port, "thermostat.setSetPoint", [{"version": "1.0", "setPoint": {"unit": "C", "value": 21.5}, "receiver": recv_obj("thermoregulation", id_by_name["Termostato Sala"])[0]["receiver"]}], get_h())
        ts = https_post(ht_port, "thermostat.getSync", recv_obj("thermoregulation", id_by_name["Termostato Sala"]), get_h())
        assert ts["result"]["modules"][0]["setPoint"]["value"] == 21.5
        assert ws_recv(ws, ws_buf)["method"] == "thermostat.onSetPoint"

        https_post(ht_port, "scene.setStatus", [{"version": "1.0", "receiver": recv_obj("scene", "11")[0]["receiver"]}], get_h())

        expected_list = ["*1*1*02##", "*1*7*01##", "*2*1*0014##", "*#4*10*#14*0215*1##", "*15*01*11##"]
        mon_data = ""
        deadline = time.time() + 2.0
        while time.time() < deadline and not all(e in mon_data for e in expected_list):
            try:
                mon_data += mon.recv(4096).decode("ascii")
            except socket.timeout:
                break
        for expected in expected_list:
            assert expected in mon_data, f"Missing {expected} in OWN monitor: {mon_data!r}"

        # 5. Verify Alarm subsystem exposure (centralUnit, partition, sensor)
        cu_scenes = https_post(ht_port, "centralUnit.getScenes", {}, get_h())
        assert cu_scenes["result"]["modules"][0]["scenes"] == []
        cu_sync = https_post(ht_port, "centralUnit.getSync", {}, get_h())
        assert cu_sync["result"]["modules"][0]["status"] == "disarmed"
        assert cu_sync["result"]["modules"][0]["scenes"] == []
        cu_diag = https_post(ht_port, "centralUnit.getDiagnostic", {}, get_h())
        assert cu_diag["result"]["modules"][0]["faults"] == []
        pt_sync = https_post(ht_port, "partition.getSync", {}, get_h())
        assert pt_sync["result"]["modules"][0]["status"] == "disarmed"
        sn_sync = https_post(ht_port, "sensor.getSync", {}, get_h())
        assert sn_sync["result"]["modules"][0]["status"] == "normal"

        # 6. Verify Media Player (mhs-player-Player)
        pl_id = id_by_name["Alexa Sala"]
        pl_sync = https_post(ht_port, "player.getSync", [{"version": "1.0", "modules": [{"receiver": recv_obj("multimedia", pl_id)[0]["receiver"]}]}], get_h())
        assert pl_sync["result"]["modules"][0]["status"] == "stop"
        pl_ip = https_post(ht_port, "player.getInfoPlay", {"version": "1.0", "receiver": recv_obj("multimedia", pl_id)[0]["receiver"]}, get_h())
        assert "infoPlay" in pl_ip["result"]["modules"][0]
        https_post(ht_port, "player.setStatus", [{"version": "1.0", "status": "play", "receiver": recv_obj("multimedia", pl_id)[0]["receiver"]}], get_h())
        assert ws_recv(ws, ws_buf)["method"] == "player.onStatus"
        https_post(ht_port, "player.setVolume", [{"version": "1.0", "volume": 42, "receiver": recv_obj("multimedia", pl_id)[0]["receiver"]}], get_h())
        assert ws_recv(ws, ws_buf)["method"] == "player.onVolume"
        https_post(ht_port, "player.setMute", [{"version": "1.0", "mute": True, "receiver": recv_obj("multimedia", pl_id)[0]["receiver"]}], get_h())
        assert ws_recv(ws, ws_buf)["method"] == "player.onMute"
        pl_adj = https_post(ht_port, "player.adjustTrack", [{"version": "1.0", "stepTrack": 1, "receiver": recv_obj("multimedia", pl_id)[0]["receiver"]}], get_h())
        assert pl_adj["result"] is True

        ws.close()
        mon.close()
        print("ALL HOMETOUCH HTTPS/WSS + YAML E2E TESTS PASSED!")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()
        os.unlink(cfg_path)


if __name__ == "__main__":
    main()
