# Crediti Open-Source & Third-Party Notices

**OpenOwnGateway** si fonda sul lavoro della community domotica e utilizza le seguenti librerie, toolchain e specifiche aperte.

---

## 1. Interfaccia Hardware & Protocollo Bus SCS (Essenziale)

### SCSGate / ESP_SCSGATE
- **Autore:** Guido Piovene
- **Documentazione & Progetto:** [Guido Piovene — ESP_SCSGATE / SCSGate](http://guidopic.altervista.org/esp_scsgate/espscsgate.pdf) (`usb_scsgate_v81.pdf`, `appunti_scs.pdf`, schema hardware PIC18F26K80 / interfaccia bus SCS)
- **Ecosistema Community Python / HA:** [`flavio/scsgate`](https://github.com/flavio/scsgate)
- **Ruolo in OpenOwnGateway:** **Componente hardware/seriale fondamentale.** OpenOwnGateway non potrebbe comunicare fisicamente con il bus BTicino SCS senza il modulo **SCSGate** e il relativo protocollo seriale (`115200 8N1`, init `@\x16`, `@MA`, `@F2`/`@F3`, `@Y3`, `@b`, TX `@W`, RX `@r`).

---

## 2. Librerie Software Incluse / Linkate

### cJSON
- **Autore:** Dave Gamble e cJSON contributors
- **Repository:** https://github.com/DaveGamble/cJSON
- **Licenza:** MIT License
- **Utilizzo:** Parsing e serializzazione JSON nel bridge opzionale HomeTouch 3488 e nelle chiamate REST verso Home Assistant (`third_party/cJSON.c`, `third_party/cJSON.h`).

### OpenSSL
- **Autori:** The OpenSSL Project Authors
- **Sito / Repository:** https://www.openssl.org / https://github.com/openssl/openssl
- **Licenza:** Apache License 2.0
- **Utilizzo:** Server TLS (HTTPS/WSS porta 8080 per il bridge HomeTouch 3488), generazione certificati X.509 self-signed in memoria e primitive crittografiche.

---

## 3. Toolchain e Componenti Container

- **MinGW-w64** (ZPL 2.1 / MIT) — Cross-compilazione dell'eseguibile Windows (`OpenOwnGateway.exe`) e librerie di sistema Win32 (`ws2_32`, `bcrypt`, `crypt32`, `gdi32`, `comdlg32`, `shell32`, `advapi32`).
- **Debian Bookworm Slim** — Immagine base del container Docker / Add-on Home Assistant.
- **jq** (MIT License) — Parsing di `/data/options.json` nello script `ha_addon/run.sh` dell'add-on Home Assistant.

---

## 4. Riferimenti di Protocollo e Community

- **OpenWebNet (OWN) Specifications** — Specifiche pubbliche del protocollo OpenWebNet BTicino/Legrand (`WHO 0..25`, `WHO 10xx`).
- **OpenWebNet-HA / OWNd** — Riferimento della community per l'allineamento dello schema di autenticazione HMAC/SHA-256 `*98*2##`.
- *Nota sui marchi:* "BTicino", "MyHome", "HomeTouch" e "OpenWebNet" sono marchi dei rispettivi proprietari. Questo progetto è indipendente e non affiliato né approvato da BTicino / Legrand.
