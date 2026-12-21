# Changelog

All notable changes to **OpenOwnGateway** are documented in this file.

## [1.0.3] - 2026-12-21

### MH202 + F461 Cross-Audit & Protocol Fixes
- **Core, WHERE & Multi-Bus:** Fixed `"00"` / `"100"` area addressing, `#3` local bus suffix, `1..15` group limits, `EC`/`E4` generic fallback, `WHO=14` `arg == 0x00` unlock, and TX/RX context matching.
- **WHO 0, 1, 2, 4, 5, 6, 8, 9, 13, 14, 15, 18, 22, 25, 10xx:** Cross-audited against both MH202 and F461 decompilations (plus `bt_vct` C300X/3488):
  - Removed out-of-scope `WHO=17` local scenario engine.
  - Added `WHO=5` PIN arming/disarming (`36#<PIN5>`, `50#<PIN5>#<8zones>`) and extended `D1 C1 04` RX.
  - Added `WHO=13` `D2 00 09 06/07` Time-Master bus auto-reply (`who13_build_datetime_frames`, skipping `23:50..00:10`) and `CMD 29/35`.
  - Fixed `WHO=4` central/zone `#Z` (`C2 <Z>`), `DIM=18/20`, and `0xC0..0xC5` RX.
  - Added `WHO=18` continuous flow (`510`), nibble unpack (`211`), `515/516` RX, and **fixed F521 live back-to-back broadcast** (`0x15` `DIM=51` immediately followed by `0xA0` for `0x17` `DIM=53`).
  - Fixed `WHO=22` `1#1`/`5#1`/`"0"`, `WHAT 18..53`, `DIM 8/13`, RDS continuous flux, and `WHO=25` CEN+ `0..2047` / Dry Contact `3xx`.
- **WHO 3 & WHO 16:**
  - Fixed `WHO=3` `*#3*#N##` (`AA 00 16 14` with zone correlation in `scs_tx_ctx_t`).
  - Added `WHO=16` `des_lo=0x02` `cmd=0x8F` RX, `D1 <S> F8 34 02` FM freq+station format, `DC 00 F8 34` 8-channel matrix, and multi-frame RDS (`D1 <S> F8 35`).

### Web GUI, Deep Frame Logging & Diagnostics
- Added **Deep Frame Logging** (`deep_log_enabled`, `deep_log_path`, `deep_log_ht_path`, WHO allow/exclude filters, BT_GW/HT inclusion) with Web GUI endpoints `/api/deep_log` and `/api/deep_ht_log`, plus `10 ms` SCSGate `select()` tick.
- Exposed missing `Battery Entity` and `Battery Level Entity` inputs on alarm sensors in the Web GUI (`src/web_gui_html.h`).

### Documentation & Attribution
- Added full configuration & parameter documentation in English and Italian ([docs/DOCUMENTATION_EN.md](docs/DOCUMENTATION_EN.md), [docs/DOCUMENTATION_IT.md](docs/DOCUMENTATION_IT.md)) and code/protocol architecture docs ([docs/CODE_ARCHITECTURE_EN.md](docs/CODE_ARCHITECTURE_EN.md), [docs/CODE_ARCHITECTURE_IT.md](docs/CODE_ARCHITECTURE_IT.md)), covering SCSGate USB, SCSGate Rasby (GPIO UART & UART-USB), and upcoming `esp_scsgate` support.
- Added Feature Requests & Suggestions notice in `README.md`.
- Corrected SCSGate author attribution to **Guido Pagani** (`https://guidopic.altervista.org/esp_scsgate/panoramica.pdf`).

---

## [1.0.2] - 2026-12-19

### F461 Decompilation Alignment & Bug Fixes
- **WHO=1:** Fixed `DIM=14` Tunable White (`0x0B`) separation from `WHO=14` (`0x14`), fixed `20D0000<spd>` RX (`*1*1#<spd>*W##`), added illuminance `DIM=5/6/7` read + `DIM=5/6/7/8` write/RX (`215/210/216/217`), `WHAT=33#0/1`, and `auto_remote` RX (`B0 00 99`).
- **WHO=0/2/9/14/15:** Fixed `WHO=0` `0x80` status-request collision with `44`, added `WHO=0` `40/41` without `#N`; added `WHO=2` `WHAT 13/14/15#<N>`, `DIM=12/13`, and `209` RX; added `#4#<bus>` (`0xEC`) TX+RX on `WHO=9` and `WHO=14`; added `WHO=15` `cmd == 0x11` RX.
- **WHO=4/18/22:** Added `WHO=4` `DIM=13` (`0x80..0x86`), extended `DIM=20`, `DIM=60` TX+RX, real `WHERE` on `DIM=30/31/32`, and `C1` `0x1B..0x1F`; fixed `WHO=18` `113` vs `514` on `loc2 == 0x00, loc3 == 0x1D`; aligned `WHO=22` `where="6"` (`MP=0xF0`) and `0#...` alias.
- **WHO=10xx & Server:** Fixed `DIM=90` argument order, `KeyObjTr` `#30#<0|1>#<slot>`, `PptTr` `40#1%02u`, `DiagIdTr` 32-bit `#14`, `DiagTermoTr` `0x8F` (`WHERE` & `z==0`), DALI `103/104`, `endSelfAcquisition`, `WHO=1013` local `DIM=11`, and `*99*9##`/`*99*11##` sessions.

---

## [1.0.1] - 2026-12-16

- Fixed Windows gateway startup/launcher and SCS/OWN edge-case bugs.
- Updated application icon and translated repository into English.

---

## [1.0.0] - 2026-12-15

- Initial public release of OpenOwnGateway (clean-room OpenWebNet <-> SCSGate gateway, HomeTouch 3488 bridge & Web GUI Studio).
