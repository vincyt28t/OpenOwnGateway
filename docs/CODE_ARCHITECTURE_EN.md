# OpenOwnGateway — Code & Protocol Architecture (EN)

*(Per la versione in italiano, vedi [CODE_ARCHITECTURE_IT.md](CODE_ARCHITECTURE_IT.md) — For user configuration & parameters, see [DOCUMENTATION_EN.md](DOCUMENTATION_EN.md))*

This document provides the **complete technical reference** for the `OpenOwnGateway` codebase: architecture, source layout, SCSGate hardware & serial driver, OpenWebNet & HMAC protocol, server & observability APIs, stateful translation engine, every supported `WHO`/`WHAT`/`DIM`, HomeTouch 3488 JSON-RPC methods, Web GUI REST endpoints, `config.yaml` schema, and test suite.

---

## 1. Codebase Architecture & Module Map

OpenOwnGateway is written in strict C11 (`-std=c11 -O2 -Wall -Wextra -Werror -pedantic`) and organized into the following modules:

| File | Role |
| :--- | :--- |
| `src/main.c` | CLI parsing (`-c`, `-b`, `-p`, `-d`, `-n`, `-v`, `-w`), config loading, signal handling, startup of `web_gui`, `hometouch_server`, `scsgate`, and `own_server_run()`. |
| `include/gateway_config.h`, `src/gateway_config.c` | YAML configuration parser/serializer (`gateway_config_init_defaults`, `gateway_config_load_yaml`, `gateway_config_save_yaml`, `gateway_config_finalize_ids`) and `gateway_config_t` model. |
| `include/scsgate.h`, `src/scsgate.c` | Cross-platform serial driver (`POSIX termios` / Win32 `COMx`), `@`-command initialization, anti-race RX queue, and `@W`/`@r` wire framing. |
| `include/own_protocol.h`, `src/own_protocol.c` | OpenWebNet frame parser (`own_frame_t`), config-WHO classifier, and WHO-to-SCS-system mapper. |
| `include/own_hmac.h`, `src/own_hmac.c` | SHA-256 HMAC authentication (`*98*2##`) and legacy OPEN challenge-response (`own_open_calc_pass`). |
| `include/own_server.h`, `src/own_server.c` | Non-blocking OpenWebNet TCP server (`:20000`), session state (`CMD`/`MON`), rate-limiting, `select()` bridge loop, Deep Frame Logging, Unknown Frames Log, Reference Gateway client, and live frame ring-buffer. |
| `include/scs_translator.h`, `src/scs_translator.c` | Core translation dispatcher (`own_to_scs`, `scs_to_own`), `WHERE` parser, and stateful RX context (`scs_tx_ctx_t` for WHO 3, WHO 6/8 Intercom, WHO 16 RDS, WHO 18 F521/streams, WHO 22 RDS). |
| `src/translators/tr_common.h` | Shared translator prototypes and integer/token parsing helpers (`tr_parse_int_range`, `tr_parse_two_ints`, `tr_parse_three_ints`, `tr_parse_scs_addr`, `tr_parse_where_with_bus`, `tr_format_scs_addr`). |
| `src/translators/who0_1_2.c` | TX translators for `WHO=1` (Lighting), `WHO=2` (Automation), and `WHO=14` (Actuator Lock). |
| `src/translators/who3_4_5.c` | TX translators for `WHO=3` (Load Control), `WHO=4` (Thermoregulation), and `WHO=5` (Burglar Alarm). |
| `src/translators/who6_16.c` | TX translators for `WHO=6` & `WHO=8` (Video Door Entry call/actuators) and `WHO=16` (Sound System L2/L3). |
| `src/translators/who9_13_15.c` | TX translators for `WHO=0` (Scenarios), `WHO=9` (Auxiliary), `WHO=13` (Local RTC + Time-Master bus frames), and `WHO=15` (CEN). |
| `src/translators/who18_22_25.c` | TX translators for `WHO=18` (Energy Management + `DIM=1200` auto-update scheduler), `WHO=22` (Modern Sound Diffusion), and `WHO=25` (CEN+ / Dry Contact / IR). |
| `src/translators/who10xx.c` | TX translators for diagnostic/config `WHO=1000, 1001, 1004, 1008, 1013, 1018, 1027`. |
| `src/translators/scs_rx.c` | Stateless SCS-to-OWN decoder (`scs_std_to_own`, `scs_ext_to_own`) for 7-byte and 11-byte frames. |
| `include/vct_db.h`, `src/vct_db.c` | Thread-safe SQLite3 WAL database for long-term Intercom (`WHO=6/8`) event storage, retention pruning, and indexed paginated JSON queries. |
| `include/mqtt_client.h`, `src/mqtt_client.c` | Minimal pure-C MQTT 3.1.1 client (POSIX/WinSock, zero external deps) with auto-reconnect, keepalive `PINGREQ`, LWT availability, and QoS 0 pub/sub. |
| `include/vct_service.h`, `src/vct_service.c` | Modular Intercom (`WHO=6/8`) state machine, session lock attribution, standalone `actuator` support (`lock`/`aux`), MQTT Discovery publishing, and live WS change callback. |
| `include/hometouch_server.h`, `src/hometouch_server.c` | HomeTouch 3488 HTTPS/WSS server (`:8080`), mDNS `_netcom._tcp.local.` announcer (`:5353`), JSON-RPC dispatcher, and Home Assistant REST poller/controller. |
| `include/web_gui.h`, `src/web_gui.c`, `src/web_gui_html.h` | Embedded HTTP/WebSocket studio (`:8088` / HA Ingress), REST API handlers, and single-page HTML/JS frontend. |
| `include/win_launcher.h`, `src/win_launcher.c` | Windows Win32 tray/dialog launcher (`win_launcher_show_dialog`, `win_launcher_show_running_window`, `win_launcher_error_box`). |

---

## 2. Hardware Compatibility & Serial Driver (`src/scsgate.c`)

### 2.1 Supported & Planned Hardware

1. **SCSGate USB:** Direct USB-to-serial bridge (`115200 8N1`). Plug & play on Linux (`/dev/ttyUSB0`, `/dev/serial/by-id/...`), Home Assistant OS, and Windows (`COMx`).
2. **SCSGate Rasby (GPIO UART):**
   - **Direct on Raspberry Pi GPIO:** Plugs onto the 40-pin Raspberry Pi header (`/dev/ttyAMA0` / `/dev/serial0`). Disable the Linux serial login console (`sudo raspi-config` -> *Interface Options* -> *Serial Port* -> Login shell: **No**, Hardware: **Yes**).
   - **Via UART-to-USB Adapter (PC / Mini-PC / Server / VM):** Connect `TX ↔ RX`, `RX ↔ TX`, `GND ↔ GND` (plus power per hardware spec) to a USB-TTL converter (`FT232RL`, `CP2102`, `CH340`), then point `serial_device` to `/dev/ttyUSB0` or `COMx`.
3. **`esp_scsgate` (Planned — Coming Soon):** Network/TCP bridge support for Guido Pagani's `esp_scsgate` firmware is on the short-term roadmap.

### 2.2 SCSGate Wire Protocol & Public API (`include/scsgate.h`)

- **Serial framing:** `115200 baud, 8N1`, raw non-canonical mode (`serial_open_port`).
- **Initialization sequence (`scsgate_init`):**
  1. Reset `@\x16`
  2. Monitoring mode `@MA` (2500 ms budget, `send_cmd_expect_k`)
  3. Format `@F2` / `@F3` and `@Y3`
  4. Automatic mode `@b`
- **Anti-race TX/RX (`scsgate_send_frame` & `scsgate_poll_frame`):**
  - `drain_pending_poll()` flushes any `@r` frames arriving during `@W` transmission into an internal `queued_rx` ring buffer (`queue_push_rx` / `queue_pop_rx`) so bus events are never lost.
  - `scs_checksum()` computes the XOR checksum over payload bytes `[1 .. len-3]`.
  - Wire frames are delimited by `SCS_STX (0xA8)` and `SCS_ETX (0xA3)` (`7` bytes standard, `11` bytes extended), filtering `SCS_ACK_BYTE (0xA5)`.
- **Public functions:**
  - `bool scsgate_init(scsgate_t *dev)`
  - `void scsgate_close(scsgate_t *dev)`
  - `bool scsgate_send_frame(scsgate_t *dev, const scs_frame_t *frame)`
  - `int scsgate_poll_frame(scsgate_t *dev, scs_frame_t *out)`
  - `bool scsgate_reconnect(scsgate_t *dev)`

---

## 3. OpenWebNet Parser & HMAC Authentication

### 3.1 `own_protocol.h` / `src/own_protocol.c`

Parses raw `*...##` strings into `own_frame_t`:
- `bool own_parse_frame(const char *raw, own_frame_t *out)` — distinguishes `OWN_TYPE_CMD` (`*WHO*WHAT*WHERE##`), `OWN_TYPE_STATUS_REQ` (`*#WHO*WHERE##`), `OWN_TYPE_DIM_REQ` (`*#WHO*WHERE*DIM##`), `OWN_TYPE_DIM_WRITE` (`*#WHO*WHERE*#DIM*val...##`), and `OWN_TYPE_ACK`/`NACK`.
- `bool own_is_config_who(int who)` — returns true for `WHO >= 1000` (`1000..1027`).
- `int own_who_to_scs_sys(int who)` — maps OpenWebNet `WHO` to the SCS system nibble.

### 3.2 `own_hmac.h` / `src/own_hmac.c`

Implements OpenWebNet `*98*2##` HMAC-SHA256 authentication (mandatory when `bind` is not `127.0.0.1`) and legacy OPEN challenge-response:
- `void own_sha256_hex(const uint8_t *data, size_t len, char out_hex[65])`
- `bool own_random_bytes(uint8_t *out, size_t nbytes)`
- `bool own_hex_to_digits(const char *hex, char *out_digits, size_t out_cap)`
- `bool own_digits_to_hex(const char *digits, char *out_hex, size_t out_cap)`
- `bool own_hmac_verify_and_prove(const char *password, const char *ra_hex, ...)` — server-side verification of client proof and generation of server proof.
- `bool own_hmac_client_respond(const char *password, const char *ra_frame, ...)` — client-side responder (used by Reference Gateway client).
- `bool own_open_calc_pass(const char *password, const char *nonce_frame, ...)` — legacy `*98*1##` OPEN password calculation.

---

## 4. OpenWebNet TCP Server & Observability (`include/own_server.h`, `src/own_server.c`)

### 4.1 Sessions & Main Loop

- **Sessions:** `*99*0##` & `*99*9##` (Command session), `*99*1##` & `*99*11##` (Monitor session), `*98*2##` (HMAC auth).
- **Rate limiting:** `auth_is_locked()` / `auth_record_failure()` per client IP.
- **Event loop (`own_server_run`):** `select()` with **`10 ms`** tick when SCSGate is active (`50 ms` in `dry_run`), handling TCP clients, SCSGate RX, `who18_autoupdate_tick()`, and WHO=13 Time-Master bus replies (`D2 00 09 07 FF FF FF FF`).

### 4.2 Public Server & Telemetry Functions (`include/own_server.h`)

| Function | Purpose |
| :--- | :--- |
| `own_server_run(bind_ip, port, password, dev)` | Starts the blocking TCP server and SCSGate bridge loop. |
| `own_server_set_verbose(bool)` / `own_server_get_verbose()` | Toggles verbose OWN <-> SCS logging at runtime. |
| `own_server_set_max_clients(int)` | Updates max concurrent TCP clients. |
| `own_server_set_unknown_log(bool, path)` / `own_server_get_unknown_log()` | Enables/queries logging of unmatched SCS frames with ±5 local and BT_GW context frames. |
| `own_server_set_ref_gateway(bool, host, port, pwd)` | Connects a background monitor client to a reference BTicino gateway for live comparison. |
| `own_server_set_deep_log(bool, log_path, ht_path, whos, excl, btgw, ht)` | Configures filtered timestamped raw frame logging (`deep_log`). |
| `own_server_set_frame_cb(cb, ctx)` | Registers WebSocket broadcast callback for live frames. |
| `own_server_log_event(proto, dir, raw, note)` | Pushes an event into the ring buffer, live callback, and deep log. |
| `own_server_get_recent_frames(after_seq, out, max)` | Reads recent frames from the internal ring buffer. |
| `own_server_inject_own(own_frame)` / `own_server_inject_scs(frame)` | Thread-safe live injection from Web GUI / HomeTouch into the bus/server. |
| `own_server_get_stats(out)` | Returns `own_server_stats_t` counters (packets TX/RX, clients, errors). |

---

## 5. Translation Engine & Stateful Context (`src/scs_translator.c`, `src/translators/`)

### 5.1 Core Functions

- `bool own_to_scs(const own_frame_t *in, own_to_scs_result_t *out)` — routes `in->who` to the specific `translate_who*()` function; populates `out->frames[]` and/or `out->handled_locally` + `out->local_reply` / `out->local_event`.
- `bool scs_to_own(const scs_frame_t *in, char *out_own, size_t out_cap)` — stateless translation via `scs_std_to_own()` (7-byte) or `scs_ext_to_own()` (11-byte).
- `void scs_tx_ctx_init(scs_tx_ctx_t *ctx)` / `scs_tx_ctx_record(ctx, own, scs)` / `scs_to_own_ctx(ctx, in, out_own, out_cap)` — stateful TX/RX correlation layer (`SCS_CTX_CAP = 32`).

### 5.2 Stateful Context Handlers in `scs_to_own_ctx`

1. **`who3_f521_try_handle` (`who3_f521_ctx_t`):** Correlates `AA 00 16 <reg>` requests with `AA 00 19 <reg>` + `AA 00 1A <val>` replies for `*#3##`, `*#3*#N##` (8-bit load mask), and `*#3*10*0..4##` (voltage, current, 16-bit power, 32-bit energy).
2. **`who18_f521_try_handle` (`who18_f521_ctx_t`):**
   - Reassembles `D1/D2 <addr> <sys=x2> 35` multi-frame streams (`0x81..0x9F` header + `0xA0..0xBF` continuations) for `DIM 51..58`, `52#YY#M`, `511#M#D`, `512#M`, `513#M`, `514#M`, and `510` continuous flow.
   - Deduplicates 500 ms `0xA0` retransmissions (`last_a0_*`) and handles F521 back-to-back `0x15` (`DIM 51`) -> `0xA0` (`0x17`, `DIM 53`) broadcasts within 2000 ms.
   - Suppresses truncated 16-bit fallback frames once a 32-bit value `> 65535` has been observed (`who18_has_seen32_gt16`).
3. **`who22_rds_try_handle` (`who22_rds_ctx_t`):** Reassembles `D1/D2/D5 <mp> 8x 35` WHO=22 RDS text streams.
4. **`who16_rds_try_handle` (`who16_rds_ctx_t`):** Reassembles `D1 <src> F8 35` WHO=16 RDS streams (`loc2=0x01, loc3=0xC0, cmd=0x02` start to `arg=0x04` terminator -> `*#16*10<src>*8*...##`).
5. **`who6_8_try_handle` (`who6_8_ctx_t`):** Handles 12-bit `WHO=6/8` Intercom frames (`0..4095`, `(cmd & 0xF0) == 0x60`), deduplicates `100 ms` bus retries, absorbs `0x98 + 0xA0` selector frames (`<= 500 ms`), and pairs `0xB0 + 0x91` (`<= 2000 ms`) into `*8*1#<caller>*<callee>##`.

### 5.3 `WHO` / `WHAT` / `DIM` Implementation Matrix

| WHO | `WHAT` Commands | `DIM` Read/Write | Key SCS Frames (TX/RX) |
| :--- | :--- | :--- | :--- |
| **`0`** | `1..32`, `40/41/42#1..31`, `40/41` | — | `0x1C 0x80..0x8F`, `0x20` |
| **`1`** | `0` (OFF), `1` (ON), `0#spd`/`1#spd`, `2..10` (dim 10..100%), `11..18` (timers), `20..29` (blink), `30/31` (`30#step#spd`), `33#0/1` (polarity), `34/39` (presence `0x1D`), `50#1..15` | `1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14` (DALI2 DT8 / Tunable White `0x0B`, RGB/HSV/lux `0x15/10/16/17/07/0C`) | Std `0x12/15/1B/1D`; Ext `D1/D2/D5 ... 42/43` + `EC/E4` multi-bus |
| **`2`** | `0` (Stop), `1` (Up), `2` (Down), `10..15` + priority bits (`11#pos#pri#tp`, `12`, `13`, `14`, `15#N`) | `10, 11, 12, 13, 20, 21` (position `0..100`, slat, priority, preset) | Std `0x12` (`08/09/0A`); Ext `42/43 09` + `D5 <bus><grp> 31` |
| **`3`** | `0..3` (numeric `0..255` or `#1..#8`), status `*#3##`, `*#3*#1..8##` | `10*0..4` (`*#3*10*dim##`) | `9B <w> 12`, `B7 <1..8> 13`, `AA 00 16 14/13/12/10/11/06..09` + `19/1A` |
| **`4`** | `0..3` (mode), `102/103/111/202/203/211/302/303/311` (central), `115/215/315`, `26/27/31/39`, `3000..33000` (split `3#Z#N`), `40..45` | `0, 2, 3, 4, 5, 7, 8, 11, 12, 13, 14, 16, 17, 18, 20, 21, 29, 30, 31, 32, 60` | `C0..C5`, `D1/D2 ... 03`, `B4` temp probes, `loc1=0x34` |
| **`5`** | `0..3`, `36#<PIN5>` (disarm), `50#<PIN5>#<8zones>` (arm), RX `11..18` | Status `*#5*#N##` | `C1 CD 42/4A/4B/4C`, `B0/B4/B6/B7`, `D1 C1 04 03/04` |
| **`6` & `8`** | `0, 1, 9..12, 19..24, 31, 32` (12-bit `0..4095`; standalone `actuator` `lock`/`aux`, call pairing, camera cycling, no A/V media) | — | `95/96/98/9E/A0/A6/B0/B2/B3/B4/B5/B6/BD` `(cmd & 0xF0) == 0x60` + `EC/E4` |
| **`9`** | `0..3`, `1..9` | — | `0x12`, `EC` multi-bus `#4#<bus>` |
| **`13`** | `29`, `35` (local) | `0, 1, 22` (Time, Date, DateTime), `10..17` (local gateway info) | Local RTC + `D2 00 09 06/07` (`who13_build_datetime_frames`) |
| **`14`** | `0` (Unlock `0x00`), `1` (Lock `0xFF`) | — | Ext `42 14 00 00 00/FF` + `#4#<bus>` |
| **`15`** | `0..31` (modes `0..7` via `cmd=0x11`), `0..255` | — | Std `cmd=0x11` / CEN RX |
| **`16`** | `0, 3, 13, 23, 30, 40, 53, 101, 102`, `1001..1615`, `5001..5116`, `6001..6115` | `1, 5, 6, 7, 8, 9, 10, 11` | `9x/Ax/Bx 8x`, `D1 <S> F8 32/34/35`, `DC 00 F8 34` |
| **`18`** | `57, 71..75` (actuators/reset) | `51..59, 72, 74, 75, 113, 210..215, 510, 511..517, 1200` | `D1/D2 <addr> <sys> 32/33/34/35` + `who18_autoupdate_tick` |
| **`22`** | `0..59` (`18#1..4`, `19..30`, `33#S`, `36..43`, `44..53`, `55..59`) | `1..6, 8, 11, 12, 13, 17..20` | `9x/Ax/Bx 8x`, `D1/D2/D5 ... 33/35/38` |
| **`25`** | `11..15` (IR), `21..28` (CEN+ `0..2047`), `31/32` (Dry Contact `3xx`) | `*#25*3xx##` | `B2 90..97`, `B1 93..97`, `B4 90..92`, `#4#<bus>` |
| **`10xx`** | `1000..1027` (`WHO 1001, 1004, 1013, 1027` + generic) | `0..14, 20..23, 30..38, 40, 60..64, 90` | `KeyObjTr`, `PptTr`, `DiagIdTr`, `DiagTermoTr`, `loc1=0x02/03/04/43/44` |

---

## 6. HomeTouch 3488 Bridge (`include/hometouch_server.h`, `src/hometouch_server.c`)

- **Transport:** OpenSSL TLS (`:8080`, in-memory self-signed cert or `tls_cert`/`tls_key`) + RFC 6455 WebSocket + mDNS `_netcom._tcp.local.` (`UDP 5353`).
- **C API:** `hometouch_server_start`, `hometouch_server_stop`, `hometouch_pop_own_cmd`, `hometouch_on_own_event`, `hometouch_web_control_device`, `hometouch_web_control_alarm`.
- **JSON-RPC Methods Handled:**
  - **Gateway & Topology:** `gateway.getSalt`, `gateway.setAuth`, `gateway.getInfo`, `gateway.getConfiguration`, `gateway.getFloorsRoomsConfiguration`, `plant.getTopology`
  - **Lights & Automation:** `light.getSync`, `light.onSync`, `light.setStatus`, `light.setLevel`, `automation.getSync`, `automation.setAction`
  - **Thermoregulation:** `thermostat.getSync`, `thermostat.setMode`, `thermostat.setModeManual`, `thermostat.setSetPoint`, `thermoCentralUnit.getProgramList`, `thermoCentralUnit.setFunction`, `thermoCentralUnit.setMode`, `thermoCentralUnit.setModeManual`
  - **Media Player (HA-linked):** `player.getSync`, `player.onSync`, `player.getStatus`, `player.setStatus`, `player.getVolume`, `player.setVolume`, `player.getMute`, `player.setMute`, `player.getSource`, `player.getInfoPlay`
  - **Alarm & Sensors (HA-linked):** `centralUnit.getSync`, `centralUnit.onSync`, `centralUnit.getAlarmed`, `centralUnit.getDiagnostic`, `centralUnit.getScenes`, `partition.getSync`, `partition.onSync`, `partition.getStatus`, `partition.setStatus`, `partition.getAlarmed`, `sensor.getSync`, `sensor.onSync`, `sensor.getStatus`, `sensor.getBypass`, `sensor.setBypass`
  - **Scenes:** `scene.setStatus`

---

## 7. Web GUI Studio & Win32 Launcher (`src/web_gui.c`, `src/win_launcher.c`)

### 7.1 REST & WebSocket Endpoints (`src/web_gui.c`)

- `GET /` & WebSocket upgrade (live `own_frame_log_entry_t` stream via `on_own_frame_cb`)
- `GET /api/state` — current gateway runtime state, HomeTouch devices, alarm state
- `GET /api/stats` — packet/client counters (`own_server_get_stats`)
- `GET /api/config` & `POST /api/config` — read/update/save `config.yaml` (`apply_and_save_config_json`)
- `POST /api/send/own` — inject OpenWebNet frame (`own_server_inject_own`)
- `POST /api/send/scs` — inject raw SCS hex frame (`parse_hex_scs_frame` + `own_server_inject_scs`)
- `POST /api/control/device` & `POST /api/control/alarm` — control HomeTouch/HA entities from Web GUI
- `GET /api/ha/entities` — fetch HA entity list for mapping
- `POST /api/verbose` & `POST /api/unknown_log` — toggle runtime flags
- `GET /api/deep_log`, `POST /api/deep_log/clear`, `GET /api/deep_ht_log`, `POST /api/deep_ht_log/clear`
- `GET /api/vct` (query params: `limit`, `offset`, `type`, `unit`, `from_ms`, `to_ms`), `POST /api/vct/clear`, `POST /api/vct/open_lock` (supports live WS push `{"type":"vct_update"}` via `web_gui_notify_vct()`)

### 7.2 Win32 Launcher (`include/win_launcher.h`)

`win_launcher_show_dialog()`, `win_launcher_show_running_window()`, `win_launcher_error_box()`.

---

## 8. Configuration Schema (`gateway_config.h`) & Test Suite (`tests/`)

### 8.1 `config.yaml` Keys

- `gateway`: `bind`, `port`, `password`, `password_file`, `serial_device`, `dry_run`, `verbose`, `max_clients`, `unknown_log`, `unknown_log_path`, `deep_log`, `deep_log_path`, `deep_log_ht_path`, `deep_log_whos`, `deep_log_exclude_whos`, `deep_log_include_btgw`, `deep_log_include_ht`, `ref_gateway_enabled`, `ref_gateway_host`, `ref_gateway_port`, `ref_gateway_password`
- `web_gui`: `enabled`, `port`, `password`
- `homeassistant`: `url`, `token`, `token_file`, `poll_sec`
- `mqtt`: `enabled`, `host`, `port`, `username`, `password`, `client_id`, `topic_prefix`, `discovery_prefix`
- `vct`: `enabled`, `max_events`, `retention_days`, `db_path`, `ha_last_event_entity`, `units[]` (`address`, `name`, `kind`, `cmd_mode`, `has_lock`, `ha_entity`, `ha_lock_entity`)
- `hometouch`: `enabled`, `port`, `installer_code`, `device_id`, `firmware_version`, `plant_name`, `mdns`, `max_clients`, `tls_cert`, `tls_key`, `thermo_sys_id`, `floors[]`, `rooms[]`, `devices[]`, `scenes[]`, `alarm`

### 8.3 Intercom Modules (`vct_db`, `vct_service`, `mqtt_client`)

- **`include/vct_db.h`, `src/vct_db.c`:** Thread-safe SQLite3 WAL database storing `vct_events` (`id`, `ts_ms`, `type`, `src_addr`, `dst_addr`, `message`, `raw_own`) with indexes on `ts_ms`, `type`, `src_addr`, `dst_addr`, retention pruning, and paginated JSON queries.
- **`include/vct_service.h`, `src/vct_service.c`:** Intercom state machine (`idle`/`ringing`/`calling`/`in_call`), call-session lock attribution, standalone `WHO=6` `actuator` support (`lock` `10/23` or `aux` `12/11`), MQTT Discovery publishing, and change callback to trigger WebSocket `vct_update`.
- **`include/mqtt_client.h`, `src/mqtt_client.c`:** Minimal pure-C MQTT 3.1.1 client (POSIX/WinSock, zero external deps) with auto-reconnect, keepalive `PINGREQ`, LWT availability, QoS 0 publish/retain, and QoS 0 subscribe.

### 8.2 Automated Verification (`Makefile`)

Run `make -B all test asan && make clean`:
- `./test_gateway` — unit tests for parser, HMAC, `WHERE`, all `WHO` translators, and stateful RX contexts
- `./test_roundtrip_stress` — 1000-cycle round-trip stress tests
- `tests/test_tcp_hmac.py` — live TCP + `*98*2##` HMAC + rate-limiting E2E
- `tests/test_pty_scsgate.py` — pseudo-TTY SCSGate serial framing & `@` init E2E
- `tests/test_hometouch_wss.py` — HomeTouch HTTPS/WSS + YAML E2E
- `./test_gateway_asan` — full unit suite compiled with `-fsanitize=address,undefined`
