# OpenOwnGateway

> 🇮🇹 **Italiano (principale)** | 🇬🇧 **[English](README_EN.md)**

<p align="center">
  <img src="icon.jpeg" width="260" alt="OpenOwnGateway">
</p>

**Gateway open-source per impianti BTicino / Legrand MyHOME (MyHome) SCS**, scritto in C11 puro, che fornisce accesso diretto al bus domotico BTicino SCS tramite l'interfaccia seriale **SCSGate**.

OpenOwnGateway implementa un server **OpenWebNet TCP/IP** indipendente e multipiattaforma, permettendo la comunicazione tra i dispositivi fisici SCS e client compatibili come **Home Assistant, MyHOME Suite e altre applicazioni OpenWebNet**.

Il progetto include inoltre un **Add-on opzionale per Home Assistant**, un **bridge HTTPS/WSS per BTicino HomeTouch 3488**, il supporto **Intercom (`WHO=6/8`) con archivio SQLite e MQTT Discovery**, e una **Web GUI Studio** integrata per configurazione, monitoraggio e diagnostica.

A differenza dei gateway proprietari BTicino, OpenOwnGateway è un'implementazione *clean-room* completamente indipendente, sviluppata senza alcun binario proprietario BTicino.

Supporta un'ampia gamma di categorie `WHO` SCS, con stato di implementazione e verifica su hardware reale documentato nella matrice di compatibilità qui sotto.

---
---

> ### ⚠️ Stato del Progetto (v1.0.4)
> Il codice è in evoluzione attiva e **non tutte le categorie `WHO` o tutti i dispositivi fisici SCS sono stati testati su hardware reale**, poiché non ogni attuatore o centrale sul mercato è disponibile per le prove. Su dispositivi specifici possono verificarsi bug o incompatibilità.
>
> 📖 **Documentazione (Setup e tutti i parametri):** **[Italiano (IT)](docs/DOCUMENTATION_IT.md)** | **[English (EN)](docs/DOCUMENTATION_EN.md)**
>
> 🧠 **Architettura del Codice e Protocolli:** **[Italiano (IT)](docs/CODE_ARCHITECTURE_IT.md)** | **[English (EN)](docs/CODE_ARCHITECTURE_EN.md)**
>
> **Segnalazione Bug:** se un comando fallisce o un frame SCS non viene decodificato correttamente, apri una Issue su GitHub allegando modello del dispositivo e log raccolti con `-v` (`verbose: true`) e `unknown_log: true`.
>
> **Richieste Funzionalità e Suggerimenti:** idee, consigli e proposte di miglioramento sono sempre benvenuti! Apri liberamente una Issue su GitHub.
>
> Il feedback della community è prezioso e aiuta a rendere il progetto sempre più completo ad ogni fix.

---

## 1. Interfaccia Bus SCS: SCSGate (Requisito Hardware)

**OpenOwnGateway** utilizza il progetto hardware/firmware open **[SCSGate](https://guidopic.altervista.org/esp_scsgate/panoramica.pdf)** di **Guido Pagani** (grazie per aver fornito la scheda per i test) come ponte fisico verso il bus SCS a 27 V, insieme all'ecosistema della community [`flavio/scsgate`](https://github.com/flavio/scsgate).

Senza un modulo SCSGate collegato via USB/UART, il gateway non può comunicare col bus fisico SCS (può comunque essere avviato con `--dry-run` per testare la traduzione dei frame o usare solo il bridge HomeTouch/HA).

- **Hardware Supportato:**
  - **SCSGate USB** (plug & play via USB-seriale su Linux/HA/Windows).
  - **SCSGate Rasby** (connessione UART diretta su GPIO Raspberry Pi `/dev/serial0`, oppure su qualsiasi PC/Mini-PC/VM tramite un normale convertitore **UART-to-USB**).
- **Supporto in arrivo:** il supporto per **`esp_scsgate`** (ponte Wi-Fi/TCP) è pianificato e verrà aggiunto prossimamente. Vedi [Documentazione (IT)](docs/DOCUMENTATION_IT.md) / [Documentation (EN)](docs/DOCUMENTATION_EN.md) per cablaggi e configurazione.

### Driver Seriale (`src/scsgate.c`)
- **Parametri:** `115200 8N1` non bloccante (Win32 `COMx` su Windows, POSIX `termios` `/dev/ttyUSB*` su Linux/ARM).
- **Inizializzazione:** reset `@\x16` → monitoraggio `@MA` (budget 2500 ms) → formato `@F2`/`@F3`, `@Y3` → modalità automatica `@b` (gestione checksum `0xA8`/`CHK`/`0xA3` e filtro `0xA5`).
- **Affidabilità:** buffer RX persistente per frame `@r` frammentati (lunghezza hex `1..F`), coda anti-race interna `queued_rx` + `drain_pending_poll()` tra TX `@W` e RX `@r`, recovery `@c` sui retry e riconnessione seriale automatica.

---

## 2. Architettura a Tre Moduli

### Modulo 1 — Gateway OpenWebNet (`TCP :20000`) ↔ SCSGate
- **Sessioni (`src/own_server.c`):** supporta sessioni **Command** (`*99*0##`, `*99*9##`) e **Monitor** (`*99*1##`). Il ruolo selezionato è immutabile per l'intera connessione (`Monitor` è in sola lettura).
- **Autenticazione `*98*2##` (`src/own_hmac.c`):** schema `SHA-256` BTicino F461 / `OWNd` (`Ra || Rb || "736F70653E" || "636F70653E" || SHA256(pwd)`), distinto dall'HMAC RFC 2104 di `pyown`. Rate limiting per IP (blocco 60s dopo 3 errori), timeout handshake 10s e max 4 connessioni non autenticate per IP.
- **Sicurezza Bind:** default `127.0.0.1`; il bind su interfacce non-loopback (`0.0.0.0`) è bloccato se non è impostata una password (`-P`, `-F` o YAML).
- **Parser e Disambiguazione (`src/own_protocol.c`, `src/scs_translator.c`):** parser rigoroso (rifiuta troncamenti, overflow e comandi `WHEN`), con disambiguazione contestuale RX per opcode condivisi (`WHO=0/2` vs `1`, `WHO=1 DIM=14` vs `14`, `WHO=16` vs `22`, `WHO=1000` vs `1001`).
- **Configurazione Client (Importante):** nei client OpenWebNet (es. Home Assistant, MyHOME Suite o integrazioni terze), **imposta il modello gateway su `Generic`**. Se un client forza un profilo specifico, può filtrare o nascondere categorie `WHO` supportate dal gateway. (`WHO=13` `DIM 15/16/17` riporta modello `250`, firmware `2.0.11`, hardware `1.0.0`).

### Modulo 2 — Bridge HomeTouch 3488 (`HTTPS/WSS :8080` + `mDNS :5353`) + Home Assistant REST
> **Modulo opzionale separato:** non interferisce con il gateway OpenWebNet (`:20000`) né con la traduzione `OWN ↔ SCS`. Il suo unico scopo è collegare un pannello **BTicino HomeTouch 3488** tramite protocollo Eliot/MHS1 (`POST /services` con `salted_hash`, `WSS /bteliot/ws`, mDNS `_netcom._tcp.local.`).

#### Routing HomeTouch 3488: Bus SCS vs Home Assistant
| Categoria (`device` YAML) | Percorso Dati | Comportamento e Limiti |
| :--- | :--- | :--- |
| **`light`**, **`automation`**, **`energy`** | **Solo Bus SCS** (`SCSGate`) | Il gateway invia/riceve frame `WHO=1/2/18` usando solo l'`address` configurato (`WHERE`). Non personalizzabile via HA: espone solo ciò che supporta l'attuatore fisico sul bus. |
| **`thermostat`**, **`scene`** | **Doppio: Bus SCS o Home Assistant** | Senza `ha_entity` usa il bus SCS (`WHO=4` / `WHO=15` o `own_cmd`). Con `ha_entity` (`climate.*`, `scene.*`, `script.*`, `automation.*`) bypassa il bus e parla direttamente con HA via REST API. |
| **`alarm`** (`central_unit`, `partitions`, `sensors`) | **100% Home Assistant REST** | Non usa il bus SCS. Legge e comanda entità `alarm_control_panel.*`, `binary_sensor.*`, `sensor.*` e `switch.*` (bypass) su HA. |
| **`player`** (`mhs-player-Player`) | **100% Home Assistant REST** | Non usa il bus SCS. Collega un'entità `media_player.*` di HA al widget media del 3488 (`play`/`pause`/`stop`, volume, mute, next/prev, sorgente e metadati). |

### Modulo 3 — Web GUI Studio (`HTTP :8088` / Ingress HA) & Launcher Win32
- **Web GUI (`src/web_gui.c`):** pannello web per monitoraggio live, configurazione YAML guidata (dispositivi, stanze, allarme, player, Intercom & MQTT), iniezione frame di test e ispezione log. Integrata con Home Assistant Ingress.
- **Launcher Windows (`src/win_launcher.c`):** avviando `OpenOwnGateway.exe` senza argomenti si apre la finestra Win32 per scegliere `config.yaml`, porta `COM` e flag di avvio.

---

## 3. Provenienza Traduttori (`F461` vs `MH202`) e Stato di Verifica

I traduttori `OWN ↔ SCS` in `src/translators/` sono stati realizzati in modalità *clean-room* confrontando le specifiche ufficiali `WHO_0..25.pdf` con le librerie estratte dai firmware reali:
- **Da BTicino `F461` (`01.00.05` / `02.00.11`):** architettura `openserver`/`scsserver` (`*98*2##`, `98/99`), `WHO=0, 1, 14, 15` (`bt_luci`), `WHO=2` (`libplug_automation_tr`), `WHO=4` (`bt_termo`), `WHO=9` (`libplug_aux_tr`), `WHO=13` (OS + profilo), `WHO=18` (`bt_supervisione`), `WHO=22` (`bt_multi`, + RDS/Preset da MHS1), `WHO=25`, `WHO=10xx` base (`bt_device`, `libopenscs`, `libdiag`).
- **Da BTicino `MH202` (`01.00.24`, eseguito in `qemu-arm` + `dlopen`):** `WHO=3` (`bt_energia`), `WHO=5` (`libplug_alarm_tr.so` — allineamento TX/RX su 61 frame reali), `WHO=6` e `WHO=8` (`bt_vct` + `3488`/`C300X`), `WHO=16` (`bt_difson`), `WHO=10xx` esteso (`libdiag.so.0.0`).

### Livelli di Verifica Eseguiti
1. **🟢 Bus SCS Reale (`COM5` SCSGate + `MyHomeServer1` + `MyHomeSuite` + videocitofonia reale):** prove live su impianto fisico con adattatore SCSGate.
2. **🟡 Verifica Differenziale su Librerie Firmware Reali:** sweep su **24 VM `F461` parallele** (**626** comandi TX unici) ed emulazione ARM32 **`MH202`** (`qemu-arm` + `dlopen` sulle `.so` originali).
3. **⚪ Suite Automatica (`make -B all test asan`):** unit test (`test_gateway.c`), stress test 1.000+ cicli (`test_roundtrip_stress.c`), TCP HMAC (`test_tcp_hmac.py`), PTY seriale (`test_pty_scsgate.py`), HomeTouch WSS/YAML (`test_hometouch_wss.py`), **ASan + UBSan** e `gcc -fanalyzer`.

### Matrice di Stato `WHO`

| `WHO` | Funzione | Fonte Firmware | Verifica Software / Emulazione | Stato su Hardware SCS Reale |
| :---: | :--- | :---: | :--- | :--- |
| **`0`** | Scenari (`1..32`, `40..44`, `#4#bus`, `*#0*W##`) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Parziale** (comandi base su bus reale; varianti avanzate non confermate) |
| **`1`** | Illuminazione (ON/OFF, Dimmer, Blink, Speed/Step, `DIM 1..14`, `#4#bus`) | `F461` | Unit + Stress + PTY + F461 VM | 🟢 **Testato su bus reale** (`COM5` SCSGate + MyHomeSuite + attuatori luci) |
| **`2`** | Automazione / Tapparelle (`0/1/2`, `10/11/12`, `DIM 10/11/20/21`) | `F461` | Unit + Stress + PTY + F461 VM | 🟢 **Testato su bus reale** (`COM5` SCSGate + attuatori tapparelle) |
| **`3`** | Gestione Carichi (`0..3`, `#1..#8`, `*#3*10*0..4##`) | `MH202` | Unit + Stress + PTY TX | ⚪ **Non confermato su hardware reale** |
| **`4`** | Termoregolazione (`#0`, `#Z`, `001..899`, setpoint, `DIM 0..32`, Split/Holiday) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Parziale** (lettura/setpoint base; Split/Holiday/slave non confermati) |
| **`5`** | Antifurto SCS (`0xB4`, zone `#0..#99`, `WHAT 0..31`) | `MH202` | Unit + Stress + `MH202` (`61` frame) | ⚪ **Non confermato su hardware reale** (nessuna centrale SCS fisica) |
| **`6`** | Videocitofonia — Attuatori/Stato (12-bit `0..4095`, solo bus SCS, no A/V) | `MH202` + `3488`/`C300X` | Unit + Stress + `who6_8_ctx_t` | 🟢 **Testato su bus reale** (`351200ST`/`351100ST`/`344672`/`HT7` + serratura/ciclica/aux) |
| **`8`** | Videocitofonia — Chiamate (12-bit `0..4095`, `*8*1#<caller>*<callee>##`) | `MH202` + `3488`/`C300X` | Unit + Stress + `who6_8_ctx_t` | 🟢 **Testato su bus reale** (chiamate PE→PI, intercom PI↔PI, pairing `B0+91`, dedup `100 ms`) |
| **`9`** | Ausiliari (`0..10` su `B0 00 9A/9B/9C`) | `F461` | Unit + Stress + PTY | ⚪ **Non confermato su hardware reale** |
| **`13`** | Gestione Gateway (OS host + profilo `250` / `2.0.11`) | `F461` | Unit + F461 VM | 🟢 **Testato** (MyHomeSuite + client OWN) |
| **`14`** | Blocco/Sblocco Attuatori (`*14*0/1*W##`) | `F461` | Unit + Stress | ⚪ **Non confermato su hardware reale** |
| **`15`** | CEN (`0..31`, `#1..#3`, `AAPP` 2/4 cifre, `#4#bus`) | `F461` | Unit + Stress + PTY + F461 VM | 🟡 **Parziale** |
| **`16`** | Diffusione Sonora L2/L3 | `MH202` | Unit + Stress | ⚪ **Non confermato su hardware reale** |
| **`18`** | Gestione Energia (`5N`, `70..79`, `91xx`, `DIM 11..1200`) | `F461` | Unit + Stress + PTY TX + F461 VM | 🟡 **Parziale** (misure base; sotto-funzioni avanzate non confermate) |
| **`22`** | Multimedia / Diffusione Sonora | `F461` + `MHS1` | Unit + Stress + PTY TX + F461 VM | ⚪ **Non confermato su hardware reale** |
| **`25`** | CEN+ / Scenario Plus (`1x`, `2x`) | `F461` | Unit + Stress + PTY TX + F461 VM | ⚪ **Non confermato su hardware reale** |
| **`98/99`** | Autenticazione `*98*2##` e Sessioni | `F461` | Unit + TCP HMAC + PTY E2E | 🟢 **Testato su client reali** (MyHomeSuite, HA, client OWN) |
| **`10xx`** | Config & Diagnostica (`1000,1001,1004,1005,1008,1013,1018,1022,1027`) | `F461` + `MH202` | Unit + Stress + PTY TX + `MH202` `libdiag` | 🟡 **Parziale** (`1001`/`1013` con MyHomeSuite; altri `10xx` non confermati) |

*Fuori ambito:* `WHO 7, 10, 11, 12, 17, 19, 23, 24, 26, 27` e parametro temporale `WHEN`. Dettagli completi in [`docs/MATRICE_COMPLETEZZA_WHO.md`](docs/MATRICE_COMPLETEZZA_WHO.md).

---

## 4. Configurazione (`config.yaml` & CLI)

Copia [`examples/gateway.example.yaml`](examples/gateway.example.yaml) in `config.yaml`. I valori predefiniti corrispondono a `gateway_config_init_defaults()` (`src/gateway_config.c`).

### `gateway`
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `bind` | `"127.0.0.1"` | IP di ascolto (`"0.0.0.0"` per LAN; richiede `password` o `password_file`). |
| `port` | `20000` | Porta TCP OpenWebNet. |
| `password` | `""` | Password alfanumerica (1..30 caratteri) per `*98*2##`. |
| `password_file` | `""` | File password (su Linux richiede `chmod 600`; consigliato). |
| `serial_device` | `""` | Porta seriale SCSGate (es. `"COM3"`, `"/dev/ttyUSB0"`). |
| `dry_run` | `false` | Avvio senza hardware fisico, stampa i frame SCS tradotti. |
| `verbose` | `false` | Log dettagliato dei frame OWN e SCS. |
| `max_clients` | `16` | Numero massimo di client TCP OpenWebNet simultanei. |
| `unknown_log` | `false` | Salva su file i frame/comandi non riconosciuti. |
| `unknown_log_path` | `""` | Percorso file per `unknown_log`. |
| `deep_log` | `false` | Log grezzo separato di frame OWN/SCS/HomeTouch. |
| `deep_log_path` / `deep_log_ht_path` | `""` | Percorsi personalizzati per `deep_frames.log` / `deep_hometouch.log`. |

### `web_gui`
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `enabled` | `true` | Abilita la Web GUI Studio. |
| `port` | `8088` | Porta HTTP (usata anche da Ingress HA). |
| `password` | `""` | Password opzionale per l'accesso alla Web GUI. |

### `homeassistant` *(opzionale — Modulo 2)*
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `url` | `""` | URL base Home Assistant (es. `"http://192.168.1.100:8123"`). |
| `token` | `""` | Long-Lived Access Token di HA. |
| `token_file` | `""` | File contenente il token HA (consigliato). |
| `poll_sec` | `2` | Intervallo di polling REST verso HA (in secondi). |

### `hometouch` *(opzionale — Modulo 2)*
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `enabled` | `false` | Abilita il bridge HTTPS/WSS per HomeTouch 3488. |
| `port` | `8080` | Porta TLS HTTPS/WSS. |
| `installer_code` | `""` | Codice installatore (`salted_hash`). |
| `device_id` | `"000139c1"` | ID univoco del gateway emulato. |
| `firmware_version` | `"3.87.13"` | Versione firmware esposta al HomeTouch. |
| `plant_name` | `"Home"` | Nome impianto. |
| `mdns` | `true` | Annuncio mDNS `_netcom._tcp.local.` su UDP `5353`. |
| `max_clients` | `8` | Massimo numero di client HomeTouch simultanei. |
| `tls_cert` / `tls_key` | `""` | Percorsi PEM personalizzati (se vuoti genera certificato self-signed in memoria). |
| `floors` / `rooms` | `[]` | Piani (`id`, `name`, `number`) e stanze (`id`, `name`, `floor_id`). |
| `devices` | `[]` | Moduli: `id`, `name`, `device` (`light`, `automation`, `thermostat`, `energy`, `player`, `scene`), `type`, `address`, `room_id`, `ha_entity`, `own_cmd`. |
| `scenes` | `[]` | Scenari: `id`, `name`, `address`, `own_cmd`, `ha_entity`. |
| `alarm` | `{}` | Bridge allarme HA: `enabled`, `pin`, `central_unit`, `partitions`, `sensors` (vedi [`examples/gateway.example.yaml`](examples/gateway.example.yaml)). |

### `mqtt` *(opzionale — v1.0.4 HA Discovery)*
| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `enabled` | `false` | Abilita il client MQTT 3.1.1 integrato (zero dipendenze) per entità HA persistenti. |
| `host` / `port` | `""` / `1883` | Host e porta del broker (es. `"core-mosquitto"` su Home Assistant). |
| `username` / `password` | `""` | Credenziali opzionali del broker MQTT. |
| `client_id` | `"openowngateway"` | Identificativo client MQTT. |
| `topic_prefix` / `discovery_prefix` | `"openowngateway"` / `"homeassistant"` | Prefisso topic stato/comandi e prefisso HA Discovery. |

### `vct` *(opzionale — v1.0.4 Intercom / Videocitofonia)*
> **⚠️ Avviso Hardware (`F422`):** I bus **SCS Automazione** e **SCS Videocitofonia (A/V)** **non vanno mai collegati/accoppiati direttamente tra loro**. Per metterli in comunicazione è obbligatorio utilizzare un'interfaccia **BTicino `F422`** opportunamente configurata.
>
> **⚠️ Avviso Privacy & Disclaimer:** Sui bus SCS 2-fili condivisi l'interfaccia Intercom riceve tecnicamente la segnalazione di tutte le chiamate `WHO=6/8` in transito su quel segmento. L'autore non si assume alcuna responsabilità per usi impropri o monitoraggi non autorizzati: **non configurare o registrare posti interni (`PI`) che non appartengano a sé stessi.**

| Campo | Default | Descrizione |
| :--- | :--- | :--- |
| `enabled` | `false` | Abilita tracciamento Intercom (`WHO=6/8`), archivio SQLite e tab Web GUI live. |
| `max_events` | `200` | Dimensione pagina predefinita nella Web GUI (`16..1000`). |
| `retention_days` | `5475` | Retention eventi SQLite in giorni (`5475` = 15 anni, `0` = illimitato). |
| `db_path` | `""` | Percorso DB SQLite WAL (default: `<config_dir>/intercom_events.db`). |
| `ha_last_event_entity` | `""` | Entità REST opzionale di fallback/override per l'ultimo evento. |
| `units` | `[]` | Unità e attuatori standalone: `address` (`0..4095`), `name`, `kind` (`pe`/`pi`/`actuator`), `cmd_mode` (`lock`/`aux`), `has_lock`, `ha_entity`, `ha_lock_entity`. |

### CLI
```text
openowngateway [-c <config.yaml>] [-b <bind_ip>] [-p <port>] [-P <pwd> | -F <pwd_file>] [-d <serial_device> | --dry-run] [-v]
```

---

## 5. Compilazione, Test e Installazione

- **Linux / Raspberry Pi (`amd64`, `arm64`, `armv7`):** richiede `gcc`, `make`, `libssl-dev`, `libsqlite3-dev`.
  ```bash
  make openowngateway
  make -B all test asan   # Esegue tutti i test C, Python e ASan+UBSan
  ```
- **Windows:** scarica `OpenOwnGateway.exe` dalle **GitHub Releases** oppure cross-compila con `make windows` (`mingw-w64` + OpenSSL/SQLite3 statici).
- **Add-on Home Assistant:** in **Impostazioni → Componenti aggiuntivi → Store → ⋮ → Repository**, aggiungi `https://github.com/vincyt28t/OpenOwnGateway`, installa **OpenOwnGateway**, configura la porta seriale SCSGate e avvia.

---

## 6. Crediti e Licenza

- **Hardware / Protocollo Bus SCS:** **[SCSGate / ESP_SCSGATE](https://guidopic.altervista.org/esp_scsgate/panoramica.pdf)** (Guido Pagani) & [`flavio/scsgate`](https://github.com/flavio/scsgate).
- **Dipendenze e Crediti Completi:** [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) (**cJSON**, **OpenSSL**, **SQLite**, **MinGW-w64**, **jq**, **OWNd**).
- **Licenza:** [`LICENSE`](LICENSE) — **GNU GPLv3 / Doppia Licenza Commerciale** (open source sotto GNU GPLv3 con attribuzione autore e copyleft per modifiche pubblicate; integrazione in prodotti commerciali chiusi/proprietari richiede accordo di licenza commerciale diretto con l'autore).

---

## Appendice — Contesto Tecnico

Questo progetto nasce da una restrizione artificiale scoperta su un gateway **BTicino F460** reale: la porta `:20000` era attiva per la diagnostica (`WHO=1001`), mentre tutti i comandi di automazione, clima ed energia venivano rifiutati da una singola riga di configurazione (`BlockWho=0,1,2,9,4,14,15,18,22,29` in `/home/bticino/cfg/openserver`). Il protocollo OpenWebNet è quindi già pienamente implementato nel server BTicino (e usato internamente dall'ecosistema ufficiale), ma deliberatamente disabilitato lato utente. L'analisi comparativa dei firmware (`F460`, `F461`, `F455` in Renode/Ghidra, `MH201`, `MH202`, `MHS1`), passando dal rehosting AArch64 dell'`F461` su Raspberry Pi 3 e dal prototipo BYOF (`f461_scsgate_own_gateway`), ha portato a una riscrittura *clean-room* completa in C11 puro senza binari proprietari BTicino — rendendo i gateway originali sostituibili sull'impianto.

BTicino, MyHOME e OpenWebNet sono marchi registrati di BTicino S.p.A. / Legrand Group. Questo progetto è indipendente e non è affiliato né approvato da BTicino o Legrand.
