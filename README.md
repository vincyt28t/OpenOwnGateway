# OpenOwnGateway

Gateway **clean-room** in C11 puro (zero binari proprietari BTicino) per il bus domotico **BTicino SCS** tramite interfaccia seriale **[SCSGate](http://guidopic.altervista.org/esp_scsgate/espscsgate.pdf)**. Espone un server **OpenWebNet TCP (`:20000`)** multipiattaforma (**Windows**, **Linux**, **ARM / Raspberry Pi**, **Docker**, **Home Assistant Add-on**) e integra, come moduli separati e opzionali, una **Web GUI Studio (`:8088`)** e un **Bridge HTTPS/WSS/mDNS (`:8080`) per BTicino HomeTouch 3488** sincronizzato con **Home Assistant**, che permette di utilizzare anche gli HomeTouch configurati sull'impianto al pieno delle loro funzionalità. Consente inoltre la gestione di praticamente tutti i dispositivi BTicino SCS e la loro configurazione tramite software **MyHOME Suite**, sia in modalità avanzata che virtuale, rendendolo di fatto uno dei gateway open source BTicino SCS più completi sul web, al pari se non superiore a quelli ufficiali.

---

> ### ⚠️ Stato del Progetto (v1.0.0)
> Il codice è ancora in fase iniziale e **non tutti i `WHO` o i dispositivi fisici SCS sono stati testati su hardware reale**, non disponendo di ogni tipologia di attuatore/centrale sul mercato. Sono quindi possibili bug o incompatibilità su dispositivi specifici.
>
> **Segnalazioni:** se un comando fallisce o un frame SCS non viene decodificato correttamente, apri una Issue su GitHub allegando il modello del dispositivo e il log raccolto con `-v` (`verbose: true`) e `unknown_log: true`.
>
> Il progetto diventerà sempre più completo ad ogni bug risolto: ogni segnalazione da parte della community è quindi ben accetta.

---

## 1. Interfaccia Bus SCS: SCSGate (Requisito Hardware)

**OpenOwnGateway** utilizza come ponte fisico verso il bus SCS a 27 V il progetto open hardware/firmware **[SCSGate](http://guidopic.altervista.org/esp_scsgate/espscsgate.pdf)** di **Guido Piovene** (che ringrazio per avermi fornito la scheda per i test), affiancato dall'ecosistema community [`flavio/scsgate`](https://github.com/flavio/scsgate).

Senza un modulo SCSGate collegato via USB/UART, il gateway non può comunicare con il bus SCS fisico (può comunque avviarsi con `--dry-run` per testare la traduzione dei frame, oppure per utilizzare il solo bridge HomeTouch/HA).

### Driver Seriale (`src/scsgate.c`)
- **Parametri:** `115200 8N1` non bloccante (Win32 `COMx` su Windows, POSIX `termios` `/dev/ttyUSB*` su Linux/ARM).
- **Inizializzazione:** reset `@\x16` → monitoraggio `@MA` (budget 2500 ms) → formato `@F2`/`@F3`, `@Y3` → modalità automatica `@b` (gestione checksum `0xA8`/`CHK`/`0xA3` e filtraggio `0xA5`).
- **Affidabilità:** buffer RX persistente per frame `@r` frammentati (lunghezza hex `1..F`), coda interna `queued_rx` + `drain_pending_poll()` anti-race tra TX `@W` e RX `@r`, recovery `@c` su retry e riconnessione automatica.

---

## 2. Architettura a Tre Moduli

### Modulo 1 — Gateway OpenWebNet (`TCP :20000`) ↔ SCSGate
- **Sessioni (`src/own_server.c`):** supporta sessioni **Command** (`*99*0##`, `*99*9##`) e **Monitor** (`*99*1##`). Il ruolo scelto è immutabile per tutta la durata della connessione (`Monitor` è in sola lettura).
- **Autenticazione `*98*2##` (`src/own_hmac.c`):** schema `SHA-256` BTicino F461 / `OWNd` (`Ra || Rb || "736F70653E" || "636F70653E" || SHA256(pwd)`), diverso dall'HMAC RFC 2104 usato da `pyown`. Rate-limit per-IP (blocco 60s dopo 3 errori), timeout handshake 10s e max 4 connessioni non autenticate per IP.
- **Sicurezza bind:** default `127.0.0.1`; il bind su interfacce non-loopback (`0.0.0.0`) è bloccato senza password (`-P`, `-F` o YAML).
- **Parser & Disambiguazione (`src/own_protocol.c`, `src/scs_translator.c`):** parser rigoroso (rifiuta troncamenti, overflow e comandi `WHEN`), con disambiguazione contestuale in RX per opcode condivisi (`WHO=0/2` vs `1`, `WHO=1 DIM=14` vs `14`, `WHO=16` vs `22`, `WHO=1000` vs `1001`).
- **Configurazione lato client (Importante):** nei client OpenWebNet (es. Home Assistant, MyHOME Suite o integrazioni terze) **impostare il gateway come `Generic`** (generico). Se il client forza un profilo modello specifico, potrebbe filtrare o nascondere alcuni `WHO` che il gateway in realtà supporta. (`WHO=13` `DIM 15/16/17` risponde con modello `250`, firmware `2.0.11`, hardware `1.0.0`).

### Modulo 2 — Bridge HomeTouch 3488 (`HTTPS/WSS :8080` + `mDNS :5353`) + Home Assistant REST
> **Modulo separato e opzionale:** non interviene nel funzionamento del gateway OpenWebNet (`:20000`) né nella traduzione `OWN ↔ SCS`. Serve esclusivamente a collegare un pannello **BTicino HomeTouch 3488** tramite protocollo Eliot/MHS1 (`POST /services` con `salted_hash`, `WSS /bteliot/ws`, mDNS `_netcom._tcp.local.`).

#### Routing HomeTouch 3488: Cosa passa su Bus SCS vs Cosa passa da Home Assistant
| Categoria (`device` YAML) | Percorso Dati | Comportamento e Limiti |
| :--- | :--- | :--- |
| **`light`**, **`automation`**, **`energy`** | **Solo Bus SCS** (`SCSGate`) | Il gateway invia/riceve frame `WHO=1/2/18` usando esclusivamente l'`address` (`WHERE`) configurato. Non è modificabile via HA: espone solo ciò che l'attuatore fisico sul bus supporta. |
| **`thermostat`**, **`scene`** | **Duale: Bus SCS oppure Home Assistant** | Senza `ha_entity` usa il bus SCS (`WHO=4` / `WHO=15` o `own_cmd` tramite `address`). Con `ha_entity` valorizzato (`climate.*`, `scene.*`, `script.*`, `automation.*`) bypassa il bus e dialoga direttamente via REST API con Home Assistant. |
| **`alarm`** (`central_unit`, `partitions`, `sensors`) | **100% Home Assistant REST** | Non usa il bus SCS. Legge e comanda direttamente entità `alarm_control_panel.*`, `binary_sensor.*`, `sensor.*` e `switch.*` (bypass) su HA, risultando completamente personalizzabile lato HA. |
| **`player`** (`mhs-player-Player`) | **100% Home Assistant REST** | Non usa il bus SCS. Collega un'entità `media_player.*` di HA al widget multimediale del 3488 (`play`/`pause`/`stop`, volume, mute, next/prev, sorgente `spotify`/`webradio`/`library`/`mobile`/`deezer`/`napster`/`bluetooth`/`line-in`, metadati `track`/`artist`/`album`/`radio`). |

### Modulo 3 — Web GUI Studio (`HTTP :8088` / HA Ingress) & Launcher Win32
- **Web GUI (`src/web_gui.c`):** pannello web per monitoraggio stato, configurazione YAML guidata (dispositivi, stanze, allarme, player), invio test e consultazione log. Integrato con Home Assistant Ingress.
- **Windows Launcher (`src/win_launcher.c`):** avviando `OpenOwnGateway.exe` senza argomenti apre la finestra Win32 per selezionare `config.yaml`, porta `COM` e flag di avvio.

---

## 3. Origine dei Traduttori (`F461` vs `MH202`) e Stato Reale dei Test

I traduttori `OWN ↔ SCS` in `src/translators/` sono stati ricostruiti in *clean-room* confrontando le specifiche ufficiali `WHO_0..25.pdf` con le librerie estratte da firmware reali:
- **Da BTicino `F461` (`01.00.05` / `02.00.11`):** architettura `openserver`/`scsserver` (`*98*2##`, `98/99`), `WHO=0, 1, 14, 15` (`bt_luci`), `WHO=2` (`libplug_automation_tr`), `WHO=4` (`bt_termo`), `WHO=9` (`libplug_aux_tr`), `WHO=13` (OS + profilo), `WHO=18` (`bt_supervisione`), `WHO=22` (`bt_multi`, + RDS/Preset da MHS1), `WHO=25`, `WHO=10xx` base (`bt_device`, `libopenscs`, `libdiag`).
- **Da BTicino `MH202` (`01.00.24`, eseguito in `qemu-arm` + `dlopen`):** `WHO=3` (`bt_energia`), `WHO=5` (`libplug_alarm_tr.so` — allineamento TX/RX su 61 frame reali), `WHO=6` e `WHO=8` (`bt_vct`), `WHO=16` (`bt_difson`), `WHO=17` (`bt_taskmanager`), `WHO=10xx` estesi (`libdiag.so.0.0`: `DiagGenTr`, Key Objects, DALI, Scenari PPT, `OPN_OpenScsDiagIdTr`).

### Livelli di Verifica Eseguiti
1. **🟢 Bus SCS reale (`COM5` SCSGate + `MyHomeServer1` + `MyHomeSuite`):** test live su impianto fisico con chiavetta SCSGate. *(Il pannello HomeTouch 3488 è stato testato separatamente solo per il Modulo 2 HTTPS/WSS).*
2. **🟡 Verifica differenziale su librerie firmware reali:** sweep su **24 VM parallele `F461`** (**626** comandi TX unici) ed emulazione ARM32 **`MH202`** (`qemu-arm` + `dlopen` sulle `.so` originali).
3. **⚪ Suite automatica (`make -B all test asan`):** unit test (`test_gateway.c`, `322` vettori di audit), stress test 1.000+ cicli (`test_roundtrip_stress.c`), TCP HMAC (`test_tcp_hmac.py`), PTY seriale (`test_pty_scsgate.py`), HomeTouch WSS/YAML (`test_hometouch_wss.py`), **ASan + UBSan** e `gcc -fanalyzer`.

### Tabella Stato `WHO`

| `WHO` | Funzione | Origine Firmware | Verifica Software / Emulazione | Stato su Hardware SCS Reale |
| :---: | :--- | :---: | :--- | :--- |
| **`0`** | Scenari (`1..32`, `40..44`, `#4#bus`, `*#0*W##`) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Parziale** (comandi base su bus reale; varianti avanzate non confermate) |
| **`1`** | Illuminazione (ON/OFF, Dimmer, Blink, Speed/Step, `DIM 1..14`, `#4#bus`) | `F461` | Unit + Stress + PTY + F461 VM | 🟢 **Testato su bus reale** (`COM5` SCSGate + MyHomeSuite + attuatori luci) |
| **`2`** | Automazioni / Tapparelle (`0/1/2`, `10/11/12`, `DIM 10/11/20/21`) | `F461` | Unit + Stress + PTY + F461 VM | 🟢 **Testato su bus reale** (`COM5` SCSGate + attuatori tapparelle) |
| **`3`** | Gestione Carichi (`0..3`, `#1..#8`, `*#3*10*0..4##`) | `MH202` | Unit + Stress + PTY TX | ⚪ **Non confermato su hardware reale** |
| **`4`** | Termoregolazione (`#0`, `#Z`, `001..899`, setpoint, `DIM 0..32`, Split/Vacanze) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Parziale** (lettura/setpoint base; Split/Vacanze/slave non confermati) |
| **`5`** | Antifurto SCS (`0xB4`, zone `#0..#99`, `WHAT 0..31`) | `MH202` | Unit + Stress + `MH202` (`61` frame) | ⚪ **Non confermato su hardware reale** (assenza centrale SCS fisica) |
| **`6`** | Videocitofonia attuatori/stati (solo bus SCS, no A/V) | `MH202` | Unit + Stress | ⚪ **Non confermato su hardware reale** |
| **`8`** | Videocitofonia chiamate (`*8*1#...##`) | `MH202` | Unit + Stress | ⚪ **Non confermato su hardware reale** |
| **`9`** | Ausiliari (`0..10` su `B0 00 9A/9B/9C`) | `F461` | Unit + Stress + PTY | ⚪ **Non confermato su hardware reale** |
| **`13`** | Gestione Gateway (OS host + profilo `250` / `2.0.11`) | `F461` | Unit + F461 VM | 🟢 **Testato** (MyHomeSuite + client OWN) |
| **`14`** | Blocco/Sblocco attuatori (`*14*0/1*W##`) | `F461` | Unit + Stress | ⚪ **Non confermato su hardware reale** |
| **`15`** | CEN (`0..31`, `#1..#3`, 2/4 cifre `AAPP`, `#4#bus`) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Parziale** |
| **`16`** | Diffusione Sonora L2/L3 | `MH202` | Unit + Stress | ⚪ **Non confermato su hardware reale** |
| **`17`** | Scenari / Task locali (`1..300`, motore stateful locale) | `MH202` | Unit + Stress | ⚪ **Non confermato su hardware reale** |
| **`18`** | Gestione Energia (`5N`, `70..79`, `91xx`, `DIM 11..1200`) | `F461` | Unit + Stress + PTY TX + F461 VM | 🟡 **Parziale** (misure base; sotto-funzioni avanzate non confermate) |
| **`22`** | Multimedia / Diffusione Sonora | `F461` + `MHS1` | Unit + Stress + PTY TX + F461 VM | ⚪ **Non confermato su hardware reale** |
| **`25`** | CEN+ / Scenario Plus (`1x`, `2x`) | `F461` | Unit + Stress + PTY TX + F461 VM | ⚪ **Non confermato su hardware reale** |
| **`98/99`** | Autenticazione `*98*2##` & Sessioni | `F461` | Unit + TCP HMAC + PTY E2E | 🟢 **Testato su client reali** (MyHomeSuite, HA, client OWN) |
| **`10xx`** | Config & Diagnostica (`1000,1001,1004,1005,1008,1013,1018,1022,1027`) | `F461` + `MH202` | Unit + Stress + PTY TX + `MH202` `libdiag` | 🟡 **Parziale** (`1001`/`1013` con MyHomeSuite; altri `10xx` non confermati) |

*Fuori scope:* `WHO 7, 10, 11, 12, 19, 23, 24, 26, 27` e parametro temporale `WHEN`. Dettaglio completo in [`docs/MATRICE_COMPLETEZZA_WHO.md`](docs/MATRICE_COMPLETEZZA_WHO.md).

---

## 4. Configurazione (`config.yaml` e CLI)

Copia [`examples/gateway.example.yaml`](examples/gateway.example.yaml) in `config.yaml`. I valori di default riportati coincidono con `gateway_config_init_defaults()` (`src/gateway_config.c`).

### `gateway`
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `bind` | `"127.0.0.1"` | IP di ascolto (`"0.0.0.0"` per la LAN; richiede `password` o `password_file`). |
| `port` | `20000` | Porta TCP OpenWebNet. |
| `password` | `""` | Password alfanumerica (1..30 caratteri) per `*98*2##`. |
| `password_file` | `""` | File password (su Linux richiede `chmod 600`; consigliato). |
| `serial_device` | `""` | Porta seriale SCSGate (es. `"COM3"`, `"/dev/ttyUSB0"`). |
| `dry_run` | `false` | Avvia senza hardware fisico, stampando i frame SCS. |
| `verbose` | `false` | Log dettagliato frame OWN e SCS. |
| `max_clients` | `16` | Massimo client TCP OpenWebNet simultanei. |
| `unknown_log` | `false` | Salva su file i frame/comandi non riconosciuti. |
| `unknown_log_path` | `""` | Percorso del file di log per `unknown_log`. |

### `web_gui`
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `enabled` | `true` | Abilita la Web GUI Studio. |
| `port` | `8088` | Porta HTTP (usata anche da HA Ingress). |
| `password` | `""` | Password opzionale di accesso alla Web GUI. |

### `homeassistant` *(opzionale — Modulo 2)*
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `url` | `""` | URL base Home Assistant (es. `"http://192.168.1.100:8123"`). |
| `token` | `""` | Long-Lived Access Token HA. |
| `token_file` | `""` | File contenente il token HA (consigliato). |
| `poll_sec` | `2` | Intervallo di polling REST verso HA (in secondi). |

### `hometouch` *(opzionale — Modulo 2)*
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `enabled` | `false` | Abilita il bridge HTTPS/WSS per HomeTouch 3488. |
| `port` | `8080` | Porta TLS HTTPS/WSS. |
| `installer_code` | `""` | Codice installatore (`salted_hash`). |
| `device_id` | `"000139c1"` | ID univoco del gateway emulato. |
| `firmware_version` | `"3.87.13"` | Versione firmware esposta a HomeTouch. |
| `plant_name` | `"Home"` | Nome impianto. |
| `mdns` | `true` | Annuncio mDNS `_netcom._tcp.local.` su UDP `5353`. |
| `max_clients` | `8` | Massimo numero di client HomeTouch simultanei. |
| `tls_cert` / `tls_key` | `""` | Percorsi PEM personalizzati (se vuoti, genera certificato self-signed in memoria). |
| `floors` / `rooms` | `[]` | Piani (`id`, `name`, `number`) e stanze (`id`, `name`, `floor_id`). |
| `devices` | `[]` | Moduli: `id`, `name`, `device` (`light`, `automation`, `thermostat`, `energy`, `player`, `scene`), `type`, `address`, `room_id`, `ha_entity`, `own_cmd`. |
| `scenes` | `[]` | Scenari: `id`, `name`, `address`, `own_cmd`, `ha_entity`. |
| `alarm` | `{}` | Bridge allarme HA: `enabled`, `pin`, `central_unit`, `partitions`, `sensors` (vedi [`examples/gateway.example.yaml`](examples/gateway.example.yaml)). |

### CLI
```text
openowngateway [-c <config.yaml>] [-b <bind_ip>] [-p <port>] [-P <pwd> | -F <pwd_file>] [-d <serial_device> | --dry-run] [-v]
```

---

## 5. Compilazione, Test e Installazione

- **Linux / Raspberry Pi (`amd64`, `arm64`, `armv7`):** richiede `gcc`, `make`, `libssl-dev`.
  ```bash
  make openowngateway
  make -B all test asan   # Esegue tutti i test C, Python, ASan+UBSan
  ```
- **Windows:** scarica `OpenOwnGateway.exe` da **GitHub Releases** oppure cross-compila con `make windows` (`mingw-w64` + OpenSSL statico).
- **Home Assistant Add-on:** in **Impostazioni → Componenti aggiuntivi → Raccolta componenti aggiuntivi → ⋮ → Repository**, aggiungi `https://github.com/vincyt28t/OpenOwnGateway`, installa **OpenOwnGateway**, imposta la seriale SCSGate e avvia.

---

## 6. Crediti & Licenza

- **Hardware / Protocollo Bus SCS:** **[SCSGate / ESP_SCSGATE](http://guidopic.altervista.org/esp_scsgate/espscsgate.pdf)** (Guido Piovene) & [`flavio/scsgate`](https://github.com/flavio/scsgate).
- **Dipendenze e crediti completi:** [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) (**cJSON**, **OpenSSL**, **MinGW-w64**, **jq**, **OWNd**).
- **Licenza:** [`LICENSE`](LICENSE) — **GNU GPLv3 / Dual Commercial License** (open source sotto GNU GPLv3 con obbligo di crediti all'autore e copyleft per le modifiche pubblicate; l'integrazione in prodotti commerciali/proprietari chiusi richiede un accordo di licenza commerciale diretto con l'autore).

---

## Appendice — Contesto Tecnico di Origine (Estate–Dicembre 2026)

Il progetto nasce dal blocco artificiale rilevato su un gateway **BTicino F460** reale: la porta `:20000` era attiva per la diagnostica (`WHO=1001`), mentre tutti i comandi di automazione, clima ed energia venivano rifiutati tramite una semplice riga di configurazione (`BlockWho=0,1,2,9,4,14,15,18,22,29` in `/home/bticino/cfg/openserver`). Il protocollo OpenWebNet è quindi già pienamente integrato nel server BTicino (e usato internamente dallo stesso ecosistema ufficiale), ma viene deliberatamente castrato via software lato utente. L'analisi comparata dei firmware (`F460`, `F461`, `F455` in Renode/Ghidra, `MH201`, `MH202`, `MHS1`), passata prima per il rehosting AArch64 di `F461` su Raspberry Pi 3 e per il prototipo BYOF (`f461_scsgate_own_gateway`), ha richiesto mesi di lavoro fino alla riscrittura completa *clean-room* in C11 puro senza binari proprietari BTicino — rendendo di fatto superflui e pienamente sostituibili i gateway originali sull'impianto.






BTicino, MyHOME e OpenWebNet sono marchi registrati di BTicino S.p.A. / Legrand Group. Questo progetto è indipendente e non affiliato né approvato da BTicino o Legrand.
