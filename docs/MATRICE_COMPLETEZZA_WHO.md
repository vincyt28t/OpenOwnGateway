# Permanent Completeness Matrix — OWN ↔ SCSGate

This document tracks the **actual, verifiable** status of every `WHO` category within `OpenOwnGateway`, strictly distinguishing between:
- **Implemented**: `TX` (`own_to_scs`) and/or `RX` (`scs_to_own` / `scs_to_own_ctx`) present in the translators and wired into the dispatcher.
- **Independent Vector**: verified with golden vectors from official OpenWebNet specifications / extracted firmware (`F461` / `MH202` / `bt_*` / `libplug_*` / `libdiag`) in `tests/test_gateway.c` (plus deterministic stress suite `tests/test_roundtrip_stress.c`).
- **End-to-End Verified (PTY/TCP Simulator)**: verified on the compiled `openowngateway` binary over TCP + HMAC + PTY serial simulator (`tests/test_tcp_hmac.py`, `tests/test_pty_scsgate.py`).
- **Real Hardware**: physical SCS bus.

## Status Legend
- **Not Cataloged**: not yet analyzed.
- **Identified**: cataloged from specs/firmware but not yet verified in code.
- **Not Implemented**: absent from code.
- **Partially Implemented**: core functions operational, but documented sub-dimensions or commands remain unmapped or unprovable on SCS.
- **Implemented**: full TX/RX wired into the dispatcher.
- **Verified with Independent Vector**: validated with independent golden vectors in `test_gateway.c` (+ ASan/UBSan).
- **Verified End-to-End (PTY/TCP)**: also validated through the full TCP/server/PTY pipeline in `test_pty_scsgate.py` / `test_tcp_hmac.py`.
- **Verified on Real Hardware**: validated on a physical SCS bus.

## Complete WHO Inventory

| WHO | Family | Main Operations / Variants | Code Modules | TX | RX | Verified Evidence & Tests | Effective Status |
| :---: | :--- | :--- | :--- | :---: | :---: | :--- | :--- |
| **0** | Scenarios | `1..32`, `40/41#1..32`, `42`, `42#1..31` (`0x1C 0x20+N`), `43`/`44` Lock/Unlock (`0xFF`/`0xE0`), `45/46` RX (`B8/17`), `#4#<bus>` (`EC`), `0115`, `*#0*W##` + `ctx` `0x15` | `who9_13_15.c` (`translate_who0_who15`), `scs_rx.c` | ✅ | ✅ | Golden `bt_luci` (`B8 05 17 03`, `0x1C 0x20+N`) + `test_gateway.c` + `test_roundtrip_stress.c` + PTY E2E (`*0*42#3*1##`, `B8011704 -> *0*4*01##`) | Verified End-to-End (PTY/TCP) |
| **1** | Lighting | `0/1`, `0/1#<spd>`, `2..10`, `11..18`, `20..29` blink (`0x0B`), `30/31#<step>#<spd>` (`42 0D`), `50#<1..15>` timed, `1000#`, `DIM 1/2/3/6/8/9/12/14` (`42/43/44`; `DIM 14` Tunable White `0x0B`, `DIM 6` Lux `0x10`), `E4/EC` `#4#bus`, General/Area/Group `D2/D5` | `who0_1_2.c` (`translate_who1_who2`), `scs_rx.c`, `scs_translator.c` | ✅ | ✅ | Golden `WHO_1.pdf` / `bt_luci` (`B5 04 12 00`, `42 0C` HSV, `42/44 0B` Tunable White, `E4`/`EC`) + `ctx` `1#<spd>` + PTY E2E (`22`, `#12`, `EC`, `B8111200/01`) | Verified End-to-End (PTY/TCP) |
| **2** | Automation / Shutters | `0/1/2`, `10/13/14#<p1p2p3>`, `15#<1..10>`, `11/12#<step>[#<p1p2p3>]`, `DIM 10` (`43 09`), `DIM 11/12/13` (`42 09`), `DIM 20/21` (`44 09` `409` status), `#4#bus` `E4/EC` | `who0_1_2.c` (`translate_who1_who2`), `scs_rx.c`, `scs_translator.c` | ✅ | ✅ | Golden `WHO_2.pdf` / `libplug_automation_tr` (`B8 11 12 08`, `D1 .. 44 09`, `209` `13/14/15`) + PTY E2E (`*2*10#100#1*21##`, `D1210144091441F0`) | Verified End-to-End (PTY/TCP) |
| **3** | Load Management | `0..3` (`0x9B`), `#1..#8` (`0xB7`), `*#3*W##` (`0xB2`), `*#3*10*<0..4>##` (`0xAA/0x16`), RX `0xAA` (`0x18`, `0x19`, `0x1A`, `0x1B`, `0x06..0x09`, `0x10..0x14`) | `who3_4_5.c` (`translate_who3`), `scs_rx.c` | ✅ | ✅ | Golden RX `AA .. 1A/18/19/1B`, `B7 .. 13`, `B2 .. 15` (`test_gateway.c`) + PTY TX E2E (`*3*0*10##`) | Verified with Independent Vector |
| **4** | Thermoregulation | Central `#0`/`#Z`/`Z#N`, `0..45`, `102/202/302`, `103/203/303` (`93 .. 30 0F` indiv. / `C1` central), probes `001..899`, 4-frame `*#4*Z##`, `DIM 0..32, 60` incl. Split `DIM 22`, Holiday `DIM 30/31/32`, `DIM 13` `0x80..0x86` | `who3_4_5.c` (`translate_who4`), `scs_rx.c` | ✅ | ✅ | Golden `bt_termo` (`B4/B5`, `D2 .. 34`, `D1/D2 .. C1`, `A6`, `DIM 13/60`) + `test_roundtrip_stress.c` + PTY E2E (`*#4*1*#14*0215*1##`, `B5013043`) | Verified End-to-End (PTY/TCP) |
| **5** | Burglar Alarm | `0..31` (`0..18, 26, 27, 31`), central `0`/`#0..#99`, `0xB4` `0x41/42/43/44/49/4A/4E` | `who3_4_5.c` (`translate_who5`), `scs_rx.c` | ✅ | ✅ | Golden RX `0x44` (`10/20/31`), `0x43`, `0x41/42/4A` from `WHO_5.pdf` (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **6** | Video Door Entry | `WHAT 0,1,9,10,11,12,22,23,24,31,32` (`0x96/98/A6/B5/B6/BD`, `cmd=0x60`; no A/V stream) | `who6_16.c` (`translate_who6`), `scs_rx.c` | ✅ | ✅ | Golden `bt_vct` (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **8** | VCT Signals / Calls | `WHAT 0,1,9` + RX `D2 01 0F 34 01` → `*8*1#...##`; shares `0xB5/0x98` with `WHO=6` | `who6_16.c` (`translate_who8`), `scs_rx.c` | ✅ | ✅ | Golden `D2 01 0F 34 01` (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **9** | Auxiliaries | `WHAT 0..10` on `B0 00 9A/9B/9C` + `#4#bus` `EC` | `who9_13_15.c` (`translate_who9`), `scs_rx.c` | ✅ | ✅ | Golden `libplug_aux_tr.so` (`B0 00 9A 24`, `EC .. B0 00 9A 24`) + PTY E2E (`*9*1*1##`, `B0009A24 -> *9*1*2##`) | Verified End-to-End (PTY/TCP) |
| **13** | Gateway (local) | Local F461 profile: `DIM 0,1,10,11,12,15,16,17,19,22,23,24` + write `0,1,22` (`s_who13_clock_offset`, host OS IP/MAC/TZ/uptime/kernel/distro; `NACK` if MAC/OS missing) | `who9_13_15.c` (`translate_who13_local`), `own_server.c` | ✅ (local) | — | All `WHO_13.pdf` DIMs tested in `test_gateway.c`; `15/16/17` reflect F461 profile, net/time/kernel/distro read from host OS | Verified with Independent Vector |
| **14** | Actuator Lock | `*14*0/1*W##`, `*#14*W##` (`D1 W 01 42/43/44 14`) + `#4#bus` `EC` | `who0_1_2.c` (`translate_who14`), `scs_rx.c`, `scs_translator.c` | ✅ | ✅ | Disambiguated from `WHO=1 DIM=14` via `scs_to_own_ctx` (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **15** | CEN | `0..31`, `#1..#3` (`0xCD 14/10`), 2- and 4-digit addresses + `#4#<bus>` (`EC`) | `who9_13_15.c` (`translate_who0_who15`), `scs_rx.c` | ✅ | ✅ | Golden `CD 5C 10 22` (`0512`) + PTY E2E (`*15*01*11##`, `*15*02#1*0512##`, `CD021405`) | Verified End-to-End (PTY/TCP) |
| **16** | Sound Diffusion L2/L3 | `CMD 0,3,30,40,53,101,102,1001..1515`, `DIM 1,5,6,7,8,9,10,11` | `who6_16.c` (`translate_who16`), `scs_rx.c` | ✅ | ✅ | Golden `93/96`, `D1 .. F8 34 02/03` + `ctx` disambiguation vs `WHO=22` (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **17** | Scenarios / Tasks (local) | Stateful local engine `1..300`: `run_state`/`enabled_state`, `start_own`/`stop_own` actions, sequences & timers `who17_tick`, events/errors (`*#*0##` on missing/invalid IDs) | `who6_16.c` (`translate_who17`, `who17_tick`, `who17_register_scene_action`), `own_server.c` | ✅ (local) | — | Local emulation integrated into gateway loop (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **18** | Energy | `5N`, `70..79`, `7N#B`, `91xx`, `92`, `WHAT 11..14, 21..29, 51..510, 71..75, 210`, `DIM 11..19, 21..29, 51..58, 71..75, 110..127, 210..215, 401..428, 515..517, 1129..1134, 1200` + `who18_autoupdate_tick` polling (incl. `113` `0x33 00 1D` RX fix) | `who18_22_25.c` (`translate_who18`, `who18_autoupdate_tick`), `scs_rx.c`, `own_server.c` | ✅ | ✅ | Golden `WHO_18.pdf` / `bt_supervisione` (`D1 .. 34`, `51..58`, `71..75`, `26/27`, `DIM 1200`) + PTY TX E2E (`51*113`, `74#0*113`) | Verified with Independent Vector |
| **22** | Sound Diffusion / Multimedia | `WHAT 0..17, 31..33, 36..43, 55..59`, `DIM 1..7, 11, 12, 17..21`, `WHERE` variants (incl. `6` `MP=0xF0` and `0#...` alias) | `who18_22_25.c` (`translate_who22`), `scs_rx.c` | ✅ | ✅ | Golden `bt_multi` (`D5 .. 34 07/08/0C`, `0xA3/B1/D5`) + `test_roundtrip_stress.c` + PTY TX E2E (`*22*1#1*4#1##`) | Verified with Independent Vector |
| **25** | CEN+ | `1x` (`0xB1 93..97`), `2x` (`0xB2 90..97`), step `13/14`, `WHERE` variants | `who18_22_25.c` (`translate_who25`), `scs_rx.c` | ✅ | ✅ | Golden F461 (`B1 01 95 40`, `B2 0B 90 05`) + PTY TX E2E (`*25*13#0#5*11##`, `*25*21#5*211##`) | Verified with Independent Vector |
| **98/99** | Auth & Sessions | `*98*2##` F461 SHA-256, `*99*0/1/4/9/10/11##`, rate-limit, handshake timeout, role immutability | `own_hmac.c`, `own_server.c` | ✅ (local) | — | Golden F461 `openserver` + `test_tcp_hmac.py` + `test_pty_scsgate.py` | Verified End-to-End (PTY/TCP) |
| **1000** | Config/Diag (`0x01`) | `DIM 0..11, 60..64, 90`, `DIM_WRITE 4/5/60/61/63/90`, `CMD 1..6` | `who10xx.c` (`translate_who_10xx`), `scs_rx.c`, `scs_translator.c` | ✅ | ✅ | Disambiguated from `1001` via `scs_to_own_ctx` (`test_gateway.c`) | Verified with Independent Vector |
| **1001** | Config/Diag (`0x01`) | `DIM 0..11, 60..64, 90`, `DIM_WRITE 4/5/60/61/63/90`, `CMD 1..6` | `who10xx.c`, `scs_rx.c` | ✅ | ✅ | Golden `libdiag` (`D1 11 01 42 81/8C/04/FE`, `8C ch 0D`) + PTY TX E2E (`*#1001*11*0##`, `*#1001*11*#90*5*1##`) | Verified with Independent Vector |
| **1004** | Config/Diag (`0x03`) | `DIM 0..13, 60..64, 90`, `DIM_WRITE 4/5/60/61/63/90`, `CMD 1..6` | `who10xx.c`, `scs_rx.c` | ✅ | ✅ | Golden `D1 .. 42 8E/8F`, `32 8C AA`; `DIM 20..23` from `WHO_4.pdf` not mapped to SCS in `bt_device`/`libdiag` | Partially Implemented |
| **1005** | Config/Diag (`0x04`) | `DIM 0..11, 60..64, 90`, `DIM_WRITE 4/5/60/61/63/90`, `CMD 1..6` | `who10xx.c`, `scs_rx.c` | ✅ | ✅ | `SCS_SYS=0x04` TX+RX (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **1008** | Config/Diag (`0x06`) | `DIM 0..11, 60..64, 90`, `DIM_WRITE 4/5/60/61/63/90`, `CMD 1..6` | `who10xx.c`, `scs_rx.c` | ✅ | ✅ | `SCS_SYS=0x06` TX+RX (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **1013** | Config/Diag (`0x0F`) | Local (`where=""/"0"`: `DIM 0..11, 30, 31`) + bus (`SCS_SYS=0x0F`: `DIM 0..11, 60..64, 90`, `CMD 1..6`) | `who10xx.c`, `scs_rx.c` | ✅ | ✅ | `test_gateway.c` + `test_roundtrip_stress.c` | Verified with Independent Vector |
| **1018** | Config/Diag (`0x02`) | `DIM 0..11, 60..64, 90`, `DIM_WRITE 4/5/60/61/63/90`, `CMD 1..6` | `who10xx.c`, `scs_rx.c` | ✅ | ✅ | `SCS_SYS=0x02` TX+RX (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **1022** | Config/Diag (`0x08`) | `DIM 0..11, 60..64, 90`, `DIM_WRITE 4/5/60/61/63/90`, `CMD 1..6` | `who10xx.c`, `scs_rx.c` | ✅ | ✅ | `SCS_SYS=0x08` TX+RX (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |
| **1027** | Config/Diag (`0x05`) | `DIM 0..11, 60..64, 90`, `DIM_WRITE 4/5/60/61/63/90`, `CMD 1..6` | `who10xx.c`, `scs_rx.c` | ✅ | ✅ | `SCS_SYS=0x05` TX+RX (`test_gateway.c`, `test_roundtrip_stress.c`) | Verified with Independent Vector |

## Out-of-Scope WHO Categories (with Justification)

| WHO / Feature | Category | Status | Justification |
| :---: | :--- | :--- | :--- |
| **7** | Multimedia / Video Door Entry Camera (`F453AV`) | Out of scope | Official `WHO_7.pdf` (`OWN_Intro_ENG.pdf`, `F453AV`, `bt_av_media`, cam `4000-5000`); handles IP/coax A/V camera streaming & PTZ (`WHAT 0/9/120..151`), not 2-wire SCS bus actuators (`libopenscs` / `libwhere` have no `WHO=7` SCS translator). |
| **10** | Unassigned / Reserved in OpenWebNet | Out of scope | Not defined in `OWN_Intro_ENG.pdf` (`Table of WHO`); absent from `libopenscs.so` (`OPN_OpenScsWho`), `libwhere.so` (`OPN_WhereTransl`), and F461 SCS translators. |
| **11** | Unassigned / Reserved in OpenWebNet | Out of scope | Not defined in `OWN_Intro_ENG.pdf` (`Table of WHO`); absent from `libopenscs.so`, `libwhere.so`, and F461 SCS translators. |
| **12** | Unassigned / Reserved in OpenWebNet | Out of scope | Not defined in `OWN_Intro_ENG.pdf` (`Table of WHO`); absent from `libopenscs.so`, `libwhere.so`, and F461 SCS translators. |
| **19** | Unassigned / Reserved in OpenWebNet | Out of scope | Not defined in `OWN_Intro_ENG.pdf` (`Table of WHO`); absent from `libopenscs.so`, `libwhere.so`, and F461 SCS translators. |
| **23** | Unassigned / Reserved in OpenWebNet | Out of scope | Not defined in `OWN_Intro_ENG.pdf` (`Table of WHO`); absent from `libopenscs.so`, `libwhere.so`, and F461 SCS translators. |
| **24** | Lighting Management (`BMNE500` / `BMview`) | Out of scope | Official `WHO_24.pdf` (`BMNE500` / Lighting Console / `BMview`, `EN_SYSTEM` `18`); commercial/building Lighting Management system, distinct from residential `WHO=1` Lighting (`libopenscs` / `libwhere` have no `WHO=24`; DALI commissioning in F461 uses `WHO=1001`). |
| **26** | Unassigned / Reserved in OpenWebNet | Out of scope | Not defined in `OWN_Intro_ENG.pdf` (`Table of WHO`); absent from `libopenscs.so`, `libwhere.so`, and F461 SCS translators. |
| **27** | Nurse Calling / Hospital Signaling System | Out of scope | Verified in F461 `libwhere.so` (`OPN_NurseWhereTransl` → `27`/`1027`), `libopenscs.so` (`27/1027 → SCS_SYS=0x05`), and `MHCatalogue.db` `EN_SYSTEM` (`29: signaling_system / Hospital signaling system`). Runtime `WHO=27` hospital nurse-calling is out of scope for a residential gateway; `WHO=1027` (`SCS_SYS=0x05`) diagnostic/config framing is supported in `who10xx.c`. |
| **`WHEN`** | Time-parameterized frames | Out of scope | Rejected by `own_protocol.c`; time-based scheduling is handled by HA automations or local `WHO=17` tasks rather than stateless SCSGate frames. |

## Per-WHO Unimplemented Items & Rationale (Supported Categories)

| WHO | Unimplemented Items | Reason Not Implemented |
| :---: | :--- | :--- |
| **0** | `WHAT 45/46` TX | RX-only in F461 `bt_luci` (`scs_scenari`); `45/46` are status/event codes emitted by scenario units, not client commands. |
| **1** | `DIM 4` (`0..100`), `DIM 15` (`group_status`), `WHAT 34/39` (presence/absence), `misura_luci_accese` (`B1001B00`), `DIM 9 > 65535` | **Stateless overlap & client compatibility:** `DIM 4` shares `loc2=0x0D` with `DIM 1/3` (F461 uses a stateful transaction flag `bVar1`; HA/`OWNd`/3488 use `DIM 1`). `DIM 15` shares `loc2=0x07` with `WHO_1.pdf` `DIM 8/9` lamp hours (groups use `WHERE=#G`). `WHAT 34/39` share `0x12 0x00/0x01` with `ON/OFF` (requires device-type DB; keeping `ON/OFF` preserves all light feedback in HA/3488). `misura_luci_accese` is an internal F461 query with no standard OWN client syntax. `DIM 9` is 16-bit (`0x0000..0xFFFF`) on SCS. |
| **2** | Advanced `209` `op_hi=3` `DIM 11#pri` / `DIM 21` RX | `test_gateway.c` and `WHO_2.pdf` use `loc3, cmd, arg` directly for `#11*pos*slat*mode` (`0x32` = pos 50 overlaps `op_hi=3`); `WHAT 13/14/15` and `DIM 12/13` are implemented. |
| **3** | — | Core `WHO=3` (`0..3`, `#1..#8`, `*#3*W##`, `*#3*10*<0..4>##`, `0xAA` RX) is fully aligned with `MH202` `bt_energia`. |
| **4** | `C1` `0x10->108` / `0x20->507` (kept `111/211`) | **Integration compatibility:** `hometouch_server.c` (HomeTouch 3488) and HA/`OWNd` (`WHO_4.pdf`) explicitly expect `111`/`211` for `auto` mode. (`C1` `0x1B..0x1F` → `408/407/402/410/508` are implemented.) |
| **5** | `tampering 16` / `anti-panic 17` RX | Absent from extracted `F461`/`MH202` `libplug_alarm_tr` SCS frames; alarm state/events are verified on 61 real `MH202` frames. |
| **6 / 8** | Advanced `OWNd` `WHAT` & A/V streams | Absent from `F461`/`MH202` `bt_vct` SCS translators; A/V media streams are IP/SIP off-bus. |
| **9** | — | Fully aligned with `libplug_aux_tr` (including `#4#<bus>` `0xEC` TX+RX). |
| **13** | Secondary F461-internal DIMs (`2, 3, 9, 13, 20, 27, 32, 35, 40..52, 61, 70, 85..87, 110`) | Expose F461-specific hardware/cloud/internal paths (`/home/bticino/cfg/`, Eliot portal `70`, internal counters); returning synthetic values would mislead tools like `MyHome_Suite`. |
| **14** | — | Fully aligned with `bt_luci` (`2140000FF/00`, `314`, `#4#<bus>` `0xEC` TX+RX). |
| **15** | `#3` Private Raiser BUS | Absent from extracted `F461`/`MH202` firmware. |
| **16** | — | Fully aligned with `MH202` `bt_difson` (L2/L3 TX+RX). |
| **17** | Persistent flash storage across restarts | Local stateful engine (`1..300`) runs in memory; no F461 `/home/bticino/cfg/` flash persistence. |
| **18** | `WHERE 95<N>` in `DIM_REQ`; ENEL `0x4F` & 32-bit multi-frame counters (`52#M#D`, `55#Y`, `56..59`, `510..514`, `0x81/83/85`) | `95N` is absent from `WHO_18.pdf` standard profiles. `0x4F` (ENEL Chain2) and multi-frame history counters require stateful multi-frame transaction buffering, whereas `scs_rx.c` is intentionally stateless frame-per-frame. |
| **22** | `WHAT 18..53`, `DIM 22/23/24`, 8-band `DIM 21` RX aggregation, AM band (`DIM 5/11`), `volumeStep > 15` | Advanced NuVo/BTicino amplifier controls not used by HA or 3488; 8-band RX requires stateful 3-frame aggregation (`0x09/0x0A/0x0B`), whereas stateless `#1/#2/#3` is already supported; `DIM 5/11` uses FM formula (`mod=1`); SCS nibble limits `volumeStep` to `0..15`. |
| **25** | `2[256-2047]`, Dry Contact/IR `WHAT 31/32` | Absent from extracted `F461`/`MH202` SCS translators. |
| **98/99** | Legacy `*98*1##` auth, `*99*13##` (FW update), XML (`xopen`/`ownv3`/`ownv4`) | `*98*1##` (4-digit challenge) is cryptographically weak/deprecated; `*99*13##` is F461 OTA flashing; XML protocols belong to proprietary BTicino cloud daemons (`bt_mhportal`). |
| **10xx** | `WHO=1013` 3-field `DIM 6` (`%c%c*%c%c*%c%c`), `OPEN.db` entries (`00[ZAZB]*1`, `Lux 6/#6`, `1000#33#0/1`, `1008 cmd_ident`, `1027 12/15`) | `WHO=1013` `DIM 6` keeps `*#1013**6*134##` verified live with `MyHome_Suite` (`COM5`). Remaining `OPEN.db` entries are absent from `F461`/`MH202` `libdiag`. |

## Verification Notes & Documentary / Hardware Limits
- **Real Hardware:** no physical SCS bus is connected in the automated CI/test environment; see [`README.md`](../README.md) for live hardware test coverage (`COM5`).
- **F461 Complete Decompilation Alignment (`v1.0.2`, 2026-12-17):**
  - Cross-checked all 56 Ghidra 12.2 decompiled `.c` binaries (`bt_luci`, `bt_termo`, `bt_device`, `bt_supervisione`, `bt_multi`, `openserver`, `libdiag.so.1.0.0`, `libplug_automation_tr`, `libplug_aux_tr`) against `OpenOwnGateway` and resolved protocol bugs across `WHO=0, 1, 2, 4, 9, 14, 15, 18, 22, 10xx` and `*99*9/11##`, verified with `make -B all test asan` (0 warnings).
- **Local Emulations:**
  - **WHO 13** reads time, date, timezone, IP, subnet mask, MAC (or `*#*0##` if unavailable), uptime, kernel version, and distro (`DIM 23/24`) from the host OS, while model/firmware/hardware (`DIM 15/16/17`) report the reference `Generic` profile (`250`, `2.0.11`, `1.0.0`).
  - **WHO 17** implements a local stateful scene/task engine (`1..300`, `run_state`/`enabled_state`, `start_own`/`stop_own` actions translated to SCS frames and driven by `who17_tick`) compatible with OpenWebNet TCP clients when no dedicated MH202 module is present.
