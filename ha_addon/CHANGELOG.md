## 1.0.4

### Videocitofonia (`WHO=6/8`), SQLite Archive, MQTT Discovery & Standalone Actuators
- **WHO=6/8 Protocol Fixes:** Full 12-bit `0..4095` addressing (removed `- 4000` bug), `(cmd & 0xF0) == 0x60` matching, `0xB5` (`0x88/0x08/0x0C/0x98/0xB8`), `0xB0/0x91/0x9E/0xB2/0xB3/0xB4`, camera cycling (`0x98 A7/A3`, `0x9E`, `0x95`), `100 ms` retry dedup, `0x98+0xA0` absorption, and `0xB0+0x91` call pairing (`*8*1#<caller>*<callee>##`).
- **Modular Intercom Service & SQLite DB:** Extracted `vct_service.c/.h` from `hometouch_server.c` and added `vct_db.c/.h` (WAL mode, default 15-year retention `5475` days, indexed filters & pagination).
- **Standalone `WHO=6` Actuators:** Added `kind: actuator` with `cmd_mode: lock` (`*6*10/*6*23`) or `aux` (`*6*12/*6*11`), and fixed `Active` address decoding.
- **MQTT 3.1.1 & HA Discovery:** Zero-dependency `mqtt_client.c/.h` auto-creating persistent HA entities (`Last Event`, unit `binary_sensor`, lock/actuator `binary_sensor` + native `button`).
- **Web GUI & Build:** Live WebSocket refresh (`vct_update`) on the new **Intercom** tab, archive filters/pagination, **MQTT Discovery** editor in **Full Configuration**, and `libsqlite3` in `Makefile` / `ha_addon/Dockerfile`.

## 1.0.3

### MH202 + F461 Cross-Audit, WHO 3 & WHO 16, F521 Live Fix & Deep Frame Logging
- **Core & Multi-Bus:** Fixed `"00"`/`"100"` area addressing, `#3` local bus suffix, `1..15` group limits, `EC`/`E4` generic fallback, `WHO=14` `arg == 0x00`, and TX/RX context matching.
- **WHO 0/1/2/4/5/6/8/9/13/15/18/22/25/10xx:** Cross-audited against MH202 & F461 decompilations (removed out-of-scope WHO=17; added WHO=5 PIN arming/disarming, WHO=13 Time-Master bus auto-reply, WHO=4 zone/central fixes, WHO=18/22 extended & continuous flow, WHO=18 F521 back-to-back `0x15` -> `0x17` `DIM=53` broadcast fix, WHO=25 CEN+/Dry Contact/IR).
- **WHO 3 & WHO 16:** Fixed WHO=3 `*#3*#N##` (`AA 00 16 14`), added WHO=16 `des_lo=0x02` `cmd=0x8F` RX, `D1 <S> F8 34 02` freq+station format, `DC 00 F8 34` channel matrix, and multi-frame RDS (`D1 <S> F8 35`).
- **Deep Frame Logging & Web GUI:** Added raw OWN/SCS/HomeTouch deep frame logging (`deep_log_*` config, `/api/deep_log`, `/api/deep_ht_log`), `10ms` SCSGate `select()` tick, and exposed `Battery Entity` / `Battery Level Entity` for alarm sensors in the Web GUI.
- **Documentation & Attribution:** Added complete EN/IT configuration & code architecture docs (`docs/DOCUMENTATION_*.md`, `docs/CODE_ARCHITECTURE_*.md`), and corrected SCSGate author attribution to Guido Pagani (`panoramica.pdf`).

## 1.0.2

### F461 Decompilation Alignment & Bug Fixes
- **WHO=1:** Fixed `DIM=14` Tunable White (`0x0B`) separation from `WHO=14` (`0x14`), fixed `20D0000<spd>` RX (`*1*1#<spd>*W##`), added illuminance `DIM=5/6/7` read + `DIM=5/6/7/8` write/RX (`215/210/216/217`), `WHAT=33#0/1`, and `auto_remote` RX (`B0 00 99`).
- **WHO=0/2/9/14/15:** Fixed `WHO=0` `0x80` status-request collision with `44`, added `WHO=0` `40/41` without `#N`; added `WHO=2` `WHAT 13/14/15#<N>`, `DIM=12/13`, and `209` RX; added `#4#<bus>` (`0xEC`) TX+RX on `WHO=9` and `WHO=14`; added `WHO=15` `cmd == 0x11` RX.
- **WHO=4/18/22:** Added `WHO=4` `DIM=13` (`0x80..0x86`), extended `DIM=20`, `DIM=60` TX+RX, real `WHERE` on `DIM=30/31/32`, and `C1` `0x1B..0x1F`; fixed `WHO=18` `113` vs `514` on `loc2 == 0x00, loc3 == 0x1D`; aligned `WHO=22` `where="6"` (`MP=0xF0`) and `0#...` alias.
- **WHO=10xx & Server:** Fixed `DIM=90` argument order, `KeyObjTr` `#30#<0|1>#<slot>`, `PptTr` `40#1%02u`, `DiagIdTr` 32-bit `#14`, `DiagTermoTr` `0x8F` (`WHERE` & `z==0`), DALI `103/104`, `endSelfAcquisition`, `WHO=1013` local `DIM=11`, and `*99*9##`/`*99*11##` sessions.

## 1.0.1

### Bug Fixes
- Fixed Windows gateway startup/launcher and SCS/OWN edge-case bugs across `src/main.c`, `src/web_gui.c`, `src/own_server.c`, `src/scsgate.c`, `src/scs_translator.c`, and `src/translators/scs_rx.c`.

### Improvements & Assets
- Updated the application icon.
- Translated the entire repository into English (documentation, `README.md`, `THIRD_PARTY_NOTICES.md`, `ha_addon/README.md`, `docs/MATRICE_COMPLETEZZA_WHO.md`, `examples/gateway.example.yaml`, Win32 launcher UI, Web GUI, and default alarm label).

## 1.0.0

- Initial public release of OpenOwnGateway (clean-room OpenWebNet <-> SCSGate gateway, HomeTouch 3488 bridge & Web GUI Studio).
