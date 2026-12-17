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
