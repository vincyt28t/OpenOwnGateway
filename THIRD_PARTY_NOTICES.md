# Open-Source Credits & Third-Party Notices

**OpenOwnGateway** builds upon the work of the home automation community and uses the following open-source libraries, toolchains, and specifications.

---

## 1. Hardware Interface & SCS Bus Protocol (Essential)

### SCSGate / ESP_SCSGATE
- **Author:** Guido Piovene
- **Documentation & Project:** [Guido Piovene — ESP_SCSGATE / SCSGate](http://guidopic.altervista.org/esp_scsgate/espscsgate.pdf) (`usb_scsgate_v81.pdf`, `appunti_scs.pdf`, PIC18F26K80 hardware schematic / SCS bus interface)
- **Community Python / HA Ecosystem:** [`flavio/scsgate`](https://github.com/flavio/scsgate)
- **Role in OpenOwnGateway:** **Core hardware/serial component.** OpenOwnGateway cannot physically communicate with the BTicino SCS bus without the **SCSGate** module and its serial protocol (`115200 8N1`, init `@\x16`, `@MA`, `@F2`/`@F3`, `@Y3`, `@b`, TX `@W`, RX `@r`).

---

## 2. Bundled / Linked Software Libraries

### cJSON
- **Author:** Dave Gamble and cJSON contributors
- **Repository:** https://github.com/DaveGamble/cJSON
- **License:** MIT License
- **Usage:** JSON parsing and serialization in the optional HomeTouch 3488 bridge and Home Assistant REST API calls (`third_party/cJSON.c`, `third_party/cJSON.h`).

### OpenSSL
- **Authors:** The OpenSSL Project Authors
- **Website / Repository:** https://www.openssl.org / https://github.com/openssl/openssl
- **License:** Apache License 2.0
- **Usage:** TLS server (HTTPS/WSS port 8080 for the HomeTouch 3488 bridge), in-memory X.509 self-signed certificate generation, and cryptographic primitives.

---

## 3. Toolchain & Container Components

- **MinGW-w64** (ZPL 2.1 / MIT) — Cross-compilation of the Windows executable (`OpenOwnGateway.exe`) and Win32 system libraries (`ws2_32`, `bcrypt`, `crypt32`, `gdi32`, `comdlg32`, `shell32`, `advapi32`).
- **Debian Bookworm Slim** — Base image for the Docker container / Home Assistant Add-on.
- **jq** (MIT License) — Parsing `/data/options.json` in `ha_addon/run.sh` for the Home Assistant Add-on.

---

## 4. Protocol & Community References

- **OpenWebNet (OWN) Specifications** — Public BTicino/Legrand OpenWebNet protocol specifications (`WHO 0..25`, `WHO 10xx`).
- **OpenWebNet-HA / OWNd** — Community reference for aligning the `*98*2##` HMAC/SHA-256 authentication scheme.
- *Trademark notice:* "BTicino", "MyHome", "HomeTouch", and "OpenWebNet" are trademarks of their respective owners. This project is independent and neither affiliated with nor endorsed by BTicino / Legrand.
