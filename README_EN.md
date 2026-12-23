# OpenOwnGateway

> 🇬🇧 **English** | 🇮🇹 **[Italiano (principale)](README.md)**

<p align="center">
  <img src="icon.jpeg" width="260" alt="OpenOwnGateway">
</p>

**Open-source BTicino / Legrand MyHOME (MyHome) SCS gateway**, written in pure C11, providing direct access to the BTicino SCS home automation bus through the **SCSGate** serial interface.

OpenOwnGateway implements an independent, cross-platform **OpenWebNet TCP/IP server**, enabling communication between physical SCS devices and compatible clients such as **Home Assistant, MyHOME Suite and other OpenWebNet applications**.

The project also provides an optional **Home Assistant Add-on**, a **BTicino HomeTouch 3488 HTTPS/WSS bridge**, and an integrated **Web GUI Studio** for configuration, monitoring and diagnostics.

Unlike proprietary BTicino gateways, OpenOwnGateway is a completely independent, clean-room implementation developed without proprietary BTicino binaries.

It supports a broad range of SCS `WHO` categories, with implementation and hardware verification status documented in the compatibility matrix below.

---
---

> ### ⚠️ Project Status (v1.0.4)
> The codebase is actively evolving and **not all `WHO` categories or physical SCS devices have been tested on real hardware**, as not every actuator or control unit on the market is available for testing. Bugs or incompatibilities on specific devices may still occur.
>
> 📖 **Documentation (Setup & Every Parameter):** **[English (EN)](docs/DOCUMENTATION_EN.md)** | **[Italiano (IT)](docs/DOCUMENTATION_IT.md)**
>
> 🧠 **Code & Protocol Architecture:** **[English (EN)](docs/CODE_ARCHITECTURE_EN.md)** | **[Italiano (IT)](docs/CODE_ARCHITECTURE_IT.md)**
>
> **Bug Reports:** if a command fails or an SCS frame is not decoded properly, please open a GitHub Issue attaching the device model and the log collected with `-v` (`verbose: true`) and `unknown_log: true`.
>
> **Feature Requests & Suggestions:** any ideas, advice, or requests for new features and improvements are always welcome! Feel free to open a GitHub Issue to suggest new capabilities or enhancements.
>
> Community feedback and issue reports are very welcome and help make the project more complete with every fix.

---

## 1. SCS Bus Interface: SCSGate (Hardware Requirement)

**OpenOwnGateway** uses the open hardware/firmware **[SCSGate](https://guidopic.altervista.org/esp_scsgate/panoramica.pdf)** project by **Guido Pagani** (thank you for providing the board for testing) as its physical bridge to the 27 V SCS bus, alongside the community [`flavio/scsgate`](https://github.com/flavio/scsgate) ecosystem.

Without an SCSGate module connected via USB/UART, the gateway cannot communicate with the physical SCS bus (it can still be started with `--dry-run` to test frame translation, or to run only the HomeTouch/HA bridge).

- **Supported Hardware:**
  - **SCSGate USB** (plug & play via USB-serial on Linux/HA/Windows).
  - **SCSGate Rasby** (direct UART connection on Raspberry Pi GPIO `/dev/serial0`, or usable on any PC/Mini-PC/VM via a standard **UART-to-USB** converter).
- **Upcoming Support:** Support for **`esp_scsgate`** (Wi-Fi/TCP bridge) is planned and will be added soon. See [Documentation (EN)](docs/DOCUMENTATION_EN.md) / [Documentazione (IT)](docs/DOCUMENTATION_IT.md) for wiring and setup details.

### Serial Driver (`src/scsgate.c`)
- **Parameters:** `115200 8N1` non-blocking (Win32 `COMx` on Windows, POSIX `termios` `/dev/ttyUSB*` on Linux/ARM).
- **Initialization:** reset `@\x16` → monitoring `@MA` (2500 ms budget) → format `@F2`/`@F3`, `@Y3` → automatic mode `@b` (`0xA8`/`CHK`/`0xA3` checksum handling and `0xA5` filtering).
- **Reliability:** persistent RX buffer for fragmented `@r` frames (hex length `1..F`), internal `queued_rx` + `drain_pending_poll()` anti-race queue between TX `@W` and RX `@r`, `@c` recovery on retry, and automatic serial reconnection.

---

## 2. Three-Module Architecture

### Module 1 — OpenWebNet Gateway (`TCP :20000`) ↔ SCSGate
- **Sessions (`src/own_server.c`):** supports **Command** (`*99*0##`, `*99*9##`) and **Monitor** (`*99*1##`) sessions. The selected role is immutable for the lifetime of the connection (`Monitor` is read-only).
- **`*98*2##` Authentication (`src/own_hmac.c`):** BTicino F461 / `OWNd` `SHA-256` scheme (`Ra || Rb || "736F70653E" || "636F70653E" || SHA256(pwd)`), distinct from the RFC 2104 HMAC used by `pyown`. Per-IP rate limiting (60s lockout after 3 failures), 10s handshake timeout, and max 4 unauthenticated connections per IP.
- **Bind Security:** defaults to `127.0.0.1`; binding to non-loopback interfaces (`0.0.0.0`) is blocked unless a password is configured (`-P`, `-F`, or YAML).
- **Parser & Disambiguation (`src/own_protocol.c`, `src/scs_translator.c`):** strict parser (rejects truncations, overflows, and `WHEN` commands), with contextual RX disambiguation for shared opcodes (`WHO=0/2` vs `1`, `WHO=1 DIM=14` vs `14`, `WHO=16` vs `22`, `WHO=1000` vs `1001`).
- **Client Configuration (Important):** in OpenWebNet clients (e.g., Home Assistant, MyHOME Suite, or third-party integrations), **set the gateway model to `Generic`**. If a client forces a specific model profile, it may filter or hide `WHO` categories that the gateway actually supports. (`WHO=13` `DIM 15/16/17` reports model `250`, firmware `2.0.11`, hardware `1.0.0`).

### Module 2 — HomeTouch 3488 Bridge (`HTTPS/WSS :8080` + `mDNS :5353`) + Home Assistant REST
> **Separate optional module:** does not interfere with the OpenWebNet gateway (`:20000`) or `OWN ↔ SCS` translation. Its sole purpose is connecting a **BTicino HomeTouch 3488** panel via the Eliot/MHS1 protocol (`POST /services` with `salted_hash`, `WSS /bteliot/ws`, mDNS `_netcom._tcp.local.`).

#### HomeTouch 3488 Routing: SCS Bus vs Home Assistant
| Category (`device` YAML) | Data Path | Behavior & Limits |
| :--- | :--- | :--- |
| **`light`**, **`automation`**, **`energy`** | **SCS Bus Only** (`SCSGate`) | The gateway sends/receives `WHO=1/2/18` frames using only the configured `address` (`WHERE`). Cannot be customized via HA: exposes only what the physical actuator on the bus supports. |
| **`thermostat`**, **`scene`** | **Dual: SCS Bus or Home Assistant** | Without `ha_entity`, uses the SCS bus (`WHO=4` / `WHO=15` or `own_cmd` via `address`). With `ha_entity` set (`climate.*`, `scene.*`, `script.*`, `automation.*`), bypasses the bus and talks directly to Home Assistant via REST API. |
| **`alarm`** (`central_unit`, `partitions`, `sensors`) | **100% Home Assistant REST** | Does not use the SCS bus. Reads and controls `alarm_control_panel.*`, `binary_sensor.*`, `sensor.*`, and `switch.*` (bypass) entities on HA, making it fully customizable on the HA side. |
| **`player`** (`mhs-player-Player`) | **100% Home Assistant REST** | Does not use the SCS bus. Bridges an HA `media_player.*` entity to the 3488 media widget (`play`/`pause`/`stop`, volume, mute, next/prev, source `spotify`/`webradio`/`library`/`mobile`/`deezer`/`napster`/`bluetooth`/`line-in`, metadata `track`/`artist`/`album`/`radio`). |

### Module 3 — Web GUI Studio (`HTTP :8088` / HA Ingress) & Win32 Launcher
- **Web GUI (`src/web_gui.c`):** web panel for status monitoring, guided YAML configuration (devices, rooms, alarm, player), test frame injection, and log inspection. Integrated with Home Assistant Ingress.
- **Windows Launcher (`src/win_launcher.c`):** launching `OpenOwnGateway.exe` without arguments opens the Win32 dialog to pick `config.yaml`, `COM` port, and startup flags.

---

## 3. Translator Provenance (`F461` vs `MH202`) & Verification Status

The `OWN ↔ SCS` translators in `src/translators/` were built in *clean-room* style by comparing the official `WHO_0..25.pdf` specifications with libraries extracted from real firmware:
- **From BTicino `F461` (`01.00.05` / `02.00.11`):** `openserver`/`scsserver` architecture (`*98*2##`, `98/99`), `WHO=0, 1, 14, 15` (`bt_luci`), `WHO=2` (`libplug_automation_tr`), `WHO=4` (`bt_termo`), `WHO=9` (`libplug_aux_tr`), `WHO=13` (OS + profile), `WHO=18` (`bt_supervisione`), `WHO=22` (`bt_multi`, + RDS/Preset from MHS1), `WHO=25`, base `WHO=10xx` (`bt_device`, `libopenscs`, `libdiag`).
- **From BTicino `MH202` (`01.00.24`, executed in `qemu-arm` + `dlopen`):** `WHO=3` (`bt_energia`), `WHO=5` (`libplug_alarm_tr.so` — TX/RX alignment over 61 real frames), `WHO=6` and `WHO=8` (`bt_vct`), `WHO=16` (`bt_difson`), extended `WHO=10xx` (`libdiag.so.0.0`: `DiagGenTr`, Key Objects, DALI, PPT Scenarios, `OPN_OpenScsDiagIdTr`).

### Verification Levels Performed
1. **🟢 Real SCS Bus (`COM5` SCSGate + `MyHomeServer1` + `MyHomeSuite`):** live tests on a physical installation with an SCSGate adapter. *(The HomeTouch 3488 panel was tested separately for Module 2 HTTPS/WSS only).*
2. **🟡 Differential Verification Against Real Firmware Libraries:** sweep across **24 parallel `F461` VMs** (**626** unique TX commands) and **`MH202`** ARM32 emulation (`qemu-arm` + `dlopen` on original `.so` libraries).
3. **⚪ Automated Test Suite (`make -B all test asan`):** unit tests (`test_gateway.c`, `322` audit vectors), 1,000+ cycle stress test (`test_roundtrip_stress.c`), TCP HMAC (`test_tcp_hmac.py`), serial PTY (`test_pty_scsgate.py`), HomeTouch WSS/YAML (`test_hometouch_wss.py`), **ASan + UBSan**, and `gcc -fanalyzer`.

### `WHO` Status Matrix

| `WHO` | Function | Firmware Source | Software / Emulation Verification | Real SCS Hardware Status |
| :---: | :--- | :---: | :--- | :--- |
| **`0`** | Scenarios (`1..32`, `40..44`, `#4#bus`, `*#0*W##`) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Partial** (basic commands on real bus; advanced variants unconfirmed) |
| **`1`** | Lighting (ON/OFF, Dimmer, Blink, Speed/Step, `DIM 1..14`, `#4#bus`) | `F461` | Unit + Stress + PTY + F461 VM | 🟢 **Tested on real bus** (`COM5` SCSGate + MyHomeSuite + light actuators) |
| **`2`** | Automation / Shutters (`0/1/2`, `10/11/12`, `DIM 10/11/20/21`) | `F461` | Unit + Stress + PTY + F461 VM | 🟢 **Tested on real bus** (`COM5` SCSGate + shutter actuators) |
| **`3`** | Load Management (`0..3`, `#1..#8`, `*#3*10*0..4##`) | `MH202` | Unit + Stress + PTY TX | ⚪ **Unconfirmed on real hardware** |
| **`4`** | Thermoregulation (`#0`, `#Z`, `001..899`, setpoint, `DIM 0..32`, Split/Holiday) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Partial** (basic read/setpoint; Split/Holiday/slave unconfirmed) |
| **`5`** | SCS Burglar Alarm (`0xB4`, zones `#0..#99`, `WHAT 0..31`) | `MH202` | Unit + Stress + `MH202` (`61` frames) | ⚪ **Unconfirmed on real hardware** (no physical SCS alarm central) |
| **`6`** | Video Door Entry Actuators/Status (12-bit `0..4095`, SCS bus only, no A/V) | `MH202` + `3488`/`C300X` | Unit + Stress + `who6_8_ctx_t` | 🟢 **Tested on real bus** (live `351200ST`/`351100ST`/`344672`/`HT7` + lock/camera/aux) |
| **`8`** | Video Door Entry Calls (12-bit `0..4095`, `*8*1#<caller>*<callee>##`) | `MH202` + `3488`/`C300X` | Unit + Stress + `who6_8_ctx_t` | 🟢 **Tested on real bus** (PE→PI calls, PI↔PI intercom, `B0+91` pairing, `100 ms` dedup) |
| **`9`** | Auxiliaries (`0..10` on `B0 00 9A/9B/9C`) | `F461` | Unit + Stress + PTY | ⚪ **Unconfirmed on real hardware** |
| **`13`** | Gateway Management (Host OS + profile `250` / `2.0.11`) | `F461` | Unit + F461 VM | 🟢 **Tested** (MyHomeSuite + OWN clients) |
| **`14`** | Actuator Lock/Unlock (`*14*0/1*W##`) | `F461` | Unit + Stress | ⚪ **Unconfirmed on real hardware** |
| **`15`** | CEN (`0..31`, `#1..#3`, 2/4-digit `AAPP`, `#4#bus`) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Partial** |
| **`16`** | Sound Diffusion L2/L3 | `MH202` | Unit + Stress | ⚪ **Unconfirmed on real hardware** |
| **`18`** | Energy Management (`5N`, `70..79`, `91xx`, `DIM 11..1200`) | `F461` | Unit + Stress + PTY TX + F461 VM | 🟡 **Partial** (basic measurements; advanced sub-functions unconfirmed) |
| **`22`** | Multimedia / Sound Diffusion | `F461` + `MHS1` | Unit + Stress + PTY TX + F461 VM | ⚪ **Unconfirmed on real hardware** |
| **`25`** | CEN+ / Scenario Plus (`1x`, `2x`) | `F461` | Unit + Stress + PTY TX + F461 VM | ⚪ **Unconfirmed on real hardware** |
| **`98/99`** | `*98*2##` Authentication & Sessions | `F461` | Unit + TCP HMAC + PTY E2E | 🟢 **Tested on real clients** (MyHomeSuite, HA, OWN clients) |
| **`10xx`** | Config & Diagnostics (`1000,1001,1004,1005,1008,1013,1018,1022,1027`) | `F461` + `MH202` | Unit + Stress + PTY TX + `MH202` `libdiag` | 🟡 **Partial** (`1001`/`1013` with MyHomeSuite; other `10xx` unconfirmed) |

*Out of scope:* `WHO 7, 10, 11, 12, 17, 19, 23, 24, 26, 27` and time parameter `WHEN`. Full details in [`docs/MATRICE_COMPLETEZZA_WHO.md`](docs/MATRICE_COMPLETEZZA_WHO.md).

---

## 4. Configuration (`config.yaml` & CLI)

Copy [`examples/gateway.example.yaml`](examples/gateway.example.yaml) to `config.yaml`. Default values match `gateway_config_init_defaults()` (`src/gateway_config.c`).

### `gateway`
| Field | Default | Description |
| :--- | :--- | :--- |
| `bind` | `"127.0.0.1"` | Listening IP (`"0.0.0.0"` for LAN; requires `password` or `password_file`). |
| `port` | `20000` | OpenWebNet TCP port. |
| `password` | `""` | Alphanumeric password (1..30 chars) for `*98*2##`. |
| `password_file` | `""` | Password file (on Linux requires `chmod 600`; recommended). |
| `serial_device` | `""` | SCSGate serial port (e.g. `"COM3"`, `"/dev/ttyUSB0"`). |
| `dry_run` | `false` | Start without physical hardware, printing translated SCS frames. |
| `verbose` | `false` | Detailed logging of OWN and SCS frames. |
| `max_clients` | `16` | Maximum simultaneous OpenWebNet TCP clients. |
| `unknown_log` | `false` | Log unrecognized frames/commands to file. |
| `unknown_log_path` | `""` | Log file path for `unknown_log`. |
| `deep_log` | `false` | Log raw OWN/SCS/HomeTouch frames to separate deep log files. |
| `deep_log_path` / `deep_log_ht_path` | `""` | Optional custom paths for `deep_frames.log` / `deep_hometouch.log`. |

### `web_gui`
| Field | Default | Description |
| :--- | :--- | :--- |
| `enabled` | `true` | Enable the Web GUI Studio. |
| `port` | `8088` | HTTP port (also used by HA Ingress). |
| `password` | `""` | Optional password for Web GUI access. |

### `homeassistant` *(optional — Module 2)*
| Field | Default | Description |
| :--- | :--- | :--- |
| `url` | `""` | Home Assistant base URL (e.g. `"http://192.168.1.100:8123"`). |
| `token` | `""` | HA Long-Lived Access Token. |
| `token_file` | `""` | File containing the HA token (recommended). |
| `poll_sec` | `2` | REST polling interval toward HA (in seconds). |

### `hometouch` *(optional — Module 2)*
| Field | Default | Description |
| :--- | :--- | :--- |
| `enabled` | `false` | Enable the HTTPS/WSS bridge for HomeTouch 3488. |
| `port` | `8080` | TLS HTTPS/WSS port. |
| `installer_code` | `""` | Installer code (`salted_hash`). |
| `device_id` | `"000139c1"` | Unique ID of the emulated gateway. |
| `firmware_version` | `"3.87.13"` | Firmware version exposed to HomeTouch. |
| `plant_name` | `"Home"` | Plant name. |
| `mdns` | `true` | mDNS `_netcom._tcp.local.` announcement on UDP `5353`. |
| `max_clients` | `8` | Maximum simultaneous HomeTouch clients. |
| `tls_cert` / `tls_key` | `""` | Custom PEM paths (if empty, generates an in-memory self-signed certificate). |
| `floors` / `rooms` | `[]` | Floors (`id`, `name`, `number`) and rooms (`id`, `name`, `floor_id`). |
| `devices` | `[]` | Modules: `id`, `name`, `device` (`light`, `automation`, `thermostat`, `energy`, `player`, `scene`), `type`, `address`, `room_id`, `ha_entity`, `own_cmd`. |
| `scenes` | `[]` | Scenarios: `id`, `name`, `address`, `own_cmd`, `ha_entity`. |
| `alarm` | `{}` | HA alarm bridge: `enabled`, `pin`, `central_unit`, `partitions`, `sensors` (see [`examples/gateway.example.yaml`](examples/gateway.example.yaml)). |

### `mqtt` *(optional — v1.0.4 HA Discovery)*
| Field | Default | Description |
| :--- | :--- | :--- |
| `enabled` | `false` | Enable built-in zero-dependency MQTT 3.1.1 client for persistent HA entities. |
| `host` / `port` | `""` / `1883` | Broker host and port (e.g. `"core-mosquitto"` on Home Assistant). |
| `username` / `password` | `""` | Optional MQTT broker credentials. |
| `client_id` | `"openowngateway"` | MQTT client identifier. |
| `topic_prefix` / `discovery_prefix` | `"openowngateway"` / `"homeassistant"` | Base state/command topic and HA Discovery prefix. |

### `vct` *(optional — v1.0.4 Intercom / Videocitofonia)*
> **⚠️ Hardware Warning (`F422`):** The **SCS Automation** bus and the **SCS Video Door Entry (A/V)** bus must **never be directly wired/coupled together**. Bridging them requires a properly configured **BTicino `F422`** interface.
>
> **⚠️ Privacy & Disclaimer:** On shared 2-wire SCS buses, the Intercom interface technically sees all `WHO=6/8` call signaling on that segment. The author assumes no responsibility for unauthorized monitoring; **do not configure or log internal units (`PI`) that do not belong to you.**
| Field | Default | Description |
| :--- | :--- | :--- |
| `enabled` | `false` | Enable Intercom (`WHO=6/8`) tracking, SQLite archive, and live Web GUI tab. |
| `max_events` | `200` | Default page size in Web GUI (`16..1000`). |
| `retention_days` | `5475` | SQLite event retention in days (`5475` = 15 years, `0` = unlimited). |
| `db_path` | `""` | SQLite WAL database path (default: `<config_dir>/intercom_events.db`). |
| `ha_last_event_entity` | `""` | Optional REST fallback/override entity for the last event string. |
| `units` | `[]` | Units & standalone actuators: `address` (`0..4095`), `name`, `kind` (`pe`/`pi`/`actuator`), `cmd_mode` (`lock`/`aux`), `has_lock`, `ha_entity`, `ha_lock_entity`. |

### CLI
```text
openowngateway [-c <config.yaml>] [-b <bind_ip>] [-p <port>] [-P <pwd> | -F <pwd_file>] [-d <serial_device> | --dry-run] [-v]
```

---

## 5. Building, Testing & Installation

- **Linux / Raspberry Pi (`amd64`, `arm64`, `armv7`):** requires `gcc`, `make`, `libssl-dev`, `libsqlite3-dev`.
  ```bash
  make openowngateway
  make -B all test asan   # Runs all C, Python, ASan+UBSan tests
  ```
- **Windows:** download `OpenOwnGateway.exe` from **GitHub Releases** or cross-compile with `make windows` (`mingw-w64` + static OpenSSL).
- **Home Assistant Add-on:** in **Settings → Add-ons → Add-on Store → ⋮ → Repositories**, add `https://github.com/vincyt28t/OpenOwnGateway`, install **OpenOwnGateway**, configure the SCSGate serial port, and start.

---

## 6. Credits & License

- **Hardware / SCS Bus Protocol:** **[SCSGate / ESP_SCSGATE](https://guidopic.altervista.org/esp_scsgate/panoramica.pdf)** (Guido Pagani) & [`flavio/scsgate`](https://github.com/flavio/scsgate).
- **Full Dependencies & Credits:** [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) (**cJSON**, **OpenSSL**, **MinGW-w64**, **jq**, **OWNd**).
- **License:** [`LICENSE`](LICENSE) — **GNU GPLv3 / Dual Commercial License** (open source under GNU GPLv3 with author attribution and copyleft for published modifications; integration into closed/proprietary commercial products requires a direct commercial license agreement with the author).

---

## Appendix — Technical Background

This project originated from an artificial restriction discovered on a real **BTicino F460** gateway: port `:20000` was active for diagnostics (`WHO=1001`), while all automation, climate, and energy commands were rejected via a single configuration line (`BlockWho=0,1,2,9,4,14,15,18,22,29` in `/home/bticino/cfg/openserver`). The OpenWebNet protocol is therefore already fully implemented inside the BTicino server (and used internally by the official ecosystem), but deliberately disabled in software on the user side. Comparative analysis of the firmwares (`F460`, `F461`, `F455` in Renode/Ghidra, `MH201`, `MH202`, `MHS1`), progressing through AArch64 rehosting of `F461` on a Raspberry Pi 3 and the BYOF prototype (`f461_scsgate_own_gateway`), led to a complete *clean-room* rewrite in pure C11 without any proprietary BTicino binaries — making the original gateways replaceable on the installation.

BTicino, MyHOME, and OpenWebNet are registered trademarks of BTicino S.p.A. / Legrand Group. This project is independent and neither affiliated with nor endorsed by BTicino or Legrand.
