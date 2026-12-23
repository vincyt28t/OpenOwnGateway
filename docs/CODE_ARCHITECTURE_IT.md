# OpenOwnGateway — Architettura del Codice e Protocolli (IT)

*(For the English version, see [CODE_ARCHITECTURE_EN.md](CODE_ARCHITECTURE_EN.md) — Per la documentazione utente e parametri di configurazione, vedi [DOCUMENTATION_IT.md](DOCUMENTATION_IT.md))*

Questo documento è il **riferimento tecnico completo** del codice sorgente di `OpenOwnGateway`: architettura, mappa dei file, hardware SCSGate e driver seriale, protocollo OpenWebNet e autenticazione HMAC, API del server e telemetria, motore di traduzione stateful, tutti i `WHO`/`WHAT`/`DIM` implementati, metodi JSON-RPC HomeTouch 3488, endpoint REST della Web GUI, schema completo di `config.yaml` e suite di test.

---

## 1. Architettura del Codice e Mappa dei Moduli

OpenOwnGateway è scritto in C11 puro (`-std=c11 -O2 -Wall -Wextra -Werror -pedantic`) ed è strutturato nei seguenti moduli:

| File | Ruolo |
| :--- | :--- |
| `src/main.c` | Parsing CLI (`-c`, `-b`, `-p`, `-d`, `-n`, `-v`, `-w`), caricamento configurazione, gestione segnali, avvio di `web_gui`, `hometouch_server`, `scsgate` e `own_server_run()`. |
| `include/gateway_config.h`, `src/gateway_config.c` | Parser/serializzatore YAML (`gateway_config_init_defaults`, `gateway_config_load_yaml`, `gateway_config_save_yaml`, `gateway_config_finalize_ids`) e modello `gateway_config_t`. |
| `include/scsgate.h`, `src/scsgate.c` | Driver seriale multipiattaforma (`POSIX termios` / Win32 `COMx`), sequenza di inizializzazione `@`, coda RX anti-race e framing wire `@W`/`@r`. |
| `include/own_protocol.h`, `src/own_protocol.c` | Parser frame OpenWebNet (`own_frame_t`), classificatore WHO di configurazione e mappatura WHO → sistema SCS. |
| `include/own_hmac.h`, `src/own_hmac.c` | Autenticazione SHA-256 HMAC (`*98*2##`) e calcolo legacy OPEN (`own_open_calc_pass`). |
| `include/own_server.h`, `src/own_server.c` | Server TCP OpenWebNet non bloccante (`:20000`), sessioni (`CMD`/`MON`), rate-limiting, loop `select()`, Deep Frame Logging, Unknown Frames Log, client Reference Gateway e ring-buffer live. |
| `include/scs_translator.h`, `src/scs_translator.c` | Dispatcher traduzione (`own_to_scs`, `scs_to_own`), parser `WHERE` e contesto stateful RX (`scs_tx_ctx_t` per WHO 3, WHO 6/8 Intercom, WHO 16 RDS, WHO 18 F521/stream, WHO 22 RDS). |
| `src/translators/tr_common.h` | Prototipi condivisi e helper di parsing (`tr_parse_int_range`, `tr_parse_two_ints`, `tr_parse_three_ints`, `tr_parse_scs_addr`, `tr_parse_where_with_bus`, `tr_format_scs_addr`). |
| `src/translators/who0_1_2.c` | Traduttori TX per `WHO=1` (Illuminazione), `WHO=2` (Automazione) e `WHO=14` (Blocco Attuatori). |
| `src/translators/who3_4_5.c` | Traduttori TX per `WHO=3` (Gestione Carichi), `WHO=4` (Termoregolazione) e `WHO=5` (Antifurto). |
| `src/translators/who6_16.c` | Traduttori TX per `WHO=6` e `WHO=8` (Videocitofonia: avviso chiamata e attuatori) e `WHO=16` (Diffusione Sonora L2/L3). |
| `src/translators/who9_13_15.c` | Traduttori TX per `WHO=0` (Scenari), `WHO=9` (Ausiliari), `WHO=13` (RTC locale + frame bus Time-Master) e `WHO=15` (CEN). |
| `src/translators/who18_22_25.c` | Traduttori TX per `WHO=18` (Gestione Energia + scheduler auto-update `DIM=1200`), `WHO=22` (Diffusione Sonora moderna) e `WHO=25` (CEN+ / Contatti puliti / IR). |
| `src/translators/who10xx.c` | Traduttori TX per diagnostica/configurazione `WHO=1000, 1001, 1004, 1008, 1013, 1018, 1027`. |
| `src/translators/scs_rx.c` | Decoder stateless SCS → OWN (`scs_std_to_own`, `scs_ext_to_own`) per frame da 7 e 11 byte. |
| `include/vct_db.h`, `src/vct_db.c` | Database SQLite3 thread-safe in modalità WAL per archiviazione storica eventi Intercom (`WHO=6/8`), pruning per retention e query JSON paginate indicizzate. |
| `include/mqtt_client.h`, `src/mqtt_client.c` | Client MQTT 3.1.1 minimale in C puro (POSIX/WinSock, zero dipendenze esterne) con reconnect automatico, keepalive `PINGREQ`, LWT availability e pub/sub QoS 0. |
| `include/vct_service.h`, `src/vct_service.c` | Macchina a stati Intercom (`WHO=6/8`), attribuzione sessione apertura serratura, supporto attuatori `actuator` (`lock`/`aux`), MQTT Discovery e callback push WS live. |
| `include/hometouch_server.h`, `src/hometouch_server.c` | Server HTTPS/WSS HomeTouch 3488 (`:8080`), announcer mDNS `_netcom._tcp.local.` (`:5353`), dispatcher JSON-RPC e poller/controller REST verso Home Assistant. |
| `include/web_gui.h`, `src/web_gui.c`, `src/web_gui_html.h` | Studio HTTP/WebSocket integrato (`:8088` / Ingress HA), endpoint REST API e frontend HTML/JS. |
| `include/win_launcher.h`, `src/win_launcher.c` | Launcher grafico/tray Win32 per Windows (`win_launcher_show_dialog`, `win_launcher_show_running_window`, `win_launcher_error_box`). |

---

## 2. Compatibilità Hardware e Driver Seriale (`src/scsgate.c`)

### 2.1 Interfacce Supportate e Pianificate

1. **SCSGate USB:** Interfaccia USB-seriale diretta (`115200 8N1`). Plug & play su Linux (`/dev/ttyUSB0`, `/dev/serial/by-id/...`), Home Assistant OS e Windows (`COMx`).
2. **SCSGate Rasby (UART GPIO):**
   - **Direttamente su GPIO Raspberry Pi:** Si innesta sul connettore a 40 pin del Raspberry Pi (`/dev/ttyAMA0` / `/dev/serial0`). Disabilitare la console seriale Linux (`sudo raspi-config` -> *Interface Options* -> *Serial Port* -> Login shell: **No**, Hardware: **Yes**).
   - **Tramite adattatore UART-USB (PC / Mini-PC / Server / VM):** Collegare `TX ↔ RX`, `RX ↔ TX`, `GND ↔ GND` (e alimentazione secondo specifica hardware) a un convertitore USB-TTL (`FT232RL`, `CP2102`, `CH340`) e impostare `serial_device` su `/dev/ttyUSB0` o `COMx`.
3. **`esp_scsgate` (In arrivo a breve):** Il supporto di rete/TCP per il firmware `esp_scsgate` di Guido Pagani è pianificato e verrà integrato a breve.

### 2.2 Protocollo Wire SCSGate e API Pubblica (`include/scsgate.h`)

- **Parametri seriali:** `115200 baud, 8N1`, modalità raw non-canonica (`serial_open_port`).
- **Sequenza di inizializzazione (`scsgate_init`):**
  1. Reset `@\x16`
  2. Modalità monitor `@MA` (budget 2500 ms, `send_cmd_expect_k`)
  3. Formato `@F2` / `@F3` e `@Y3`
  4. Modalità automatica `@b`
- **Gestione anti-race TX/RX (`scsgate_send_frame` e `scsgate_poll_frame`):**
  - `drain_pending_poll()` svuota eventuali frame `@r` arrivati durante una trasmissione `@W` dentro un ring-buffer interno `queued_rx` (`queue_push_rx` / `queue_pop_rx`) per evitare perdite di eventi sul bus.
  - `scs_checksum()` calcola il checksum XOR sui byte di payload `[1 .. len-3]`.
  - I frame wire sono delimitati da `SCS_STX (0xA8)` e `SCS_ETX (0xA3)` (`7` byte standard, `11` byte estesi), filtrando `SCS_ACK_BYTE (0xA5)`.
- **Funzioni pubbliche:**
  - `bool scsgate_init(scsgate_t *dev)`
  - `void scsgate_close(scsgate_t *dev)`
  - `bool scsgate_send_frame(scsgate_t *dev, const scs_frame_t *frame)`
  - `int scsgate_poll_frame(scsgate_t *dev, scs_frame_t *out)`
  - `bool scsgate_reconnect(scsgate_t *dev)`

---

## 3. Parser OpenWebNet e Autenticazione HMAC

### 3.1 `own_protocol.h` / `src/own_protocol.c`

Analizza stringhe `*...##` nella struct `own_frame_t`:
- `bool own_parse_frame(const char *raw, own_frame_t *out)` — distingue `OWN_TYPE_CMD` (`*WHO*WHAT*WHERE##`), `OWN_TYPE_STATUS_REQ` (`*#WHO*WHERE##`), `OWN_TYPE_DIM_REQ` (`*#WHO*WHERE*DIM##`), `OWN_TYPE_DIM_WRITE` (`*#WHO*WHERE*#DIM*val...##`), e `OWN_TYPE_ACK`/`NACK`.
- `bool own_is_config_who(int who)` — vero per `WHO >= 1000` (`1000..1027`).
- `int own_who_to_scs_sys(int who)` — mappa il `WHO` OpenWebNet sul nibble di sistema SCS.

### 3.2 `own_hmac.h` / `src/own_hmac.c`

Implementa l'autenticazione OpenWebNet `*98*2##` basata su SHA-256 HMAC (obbligatoria quando `bind` è diverso da `127.0.0.1`) e il calcolo legacy OPEN:
- `void own_sha256_hex(const uint8_t *data, size_t len, char out_hex[65])`
- `bool own_random_bytes(uint8_t *out, size_t nbytes)`
- `bool own_hex_to_digits(const char *hex, char *out_digits, size_t out_cap)`
- `bool own_digits_to_hex(const char *digits, char *out_hex, size_t out_cap)`
- `bool own_hmac_verify_and_prove(const char *password, const char *ra_hex, ...)` — verifica lato server della prova client e generazione della prova server.
- `bool own_hmac_client_respond(const char *password, const char *ra_frame, ...)` — risposta lato client (usata dal client Reference Gateway).
- `bool own_open_calc_pass(const char *password, const char *nonce_frame, ...)` — calcolo password legacy `*98*1##` OPEN.

---

## 4. Server OpenWebNet TCP e Osservabilità (`include/own_server.h`, `src/own_server.c`)

### 4.1 Sessioni e Loop Principale

- **Sessioni:** `*99*0##` e `*99*9##` (sessione Comandi), `*99*1##` e `*99*11##` (sessione Monitor), `*98*2##` (auth HMAC).
- **Rate limiting:** `auth_is_locked()` / `auth_record_failure()` per singolo IP client.
- **Event loop (`own_server_run`):** `select()` con tick da **`10 ms`** quando SCSGate è attivo (`50 ms` in `dry_run`), gestendo client TCP, RX SCSGate, `who18_autoupdate_tick()` e risposte Time-Master WHO=13 sul bus (`D2 00 09 07 FF FF FF FF`).

### 4.2 Funzioni Pubbliche di Server e Telemetria (`include/own_server.h`)

| Funzione | Scopo |
| :--- | :--- |
| `own_server_run(bind_ip, port, password, dev)` | Avvia il server TCP bloccante e il ponte verso SCSGate. |
| `own_server_set_verbose(bool)` / `own_server_get_verbose()` | Attiva/disattiva il log verboso OWN <-> SCS a runtime. |
| `own_server_set_max_clients(int)` | Imposta il numero massimo di client TCP simultanei. |
| `own_server_set_unknown_log(bool, path)` / `own_server_get_unknown_log()` | Attiva/legge il log dei frame SCS non riconosciuti con contesto ±5 frame locali e BT_GW. |
| `own_server_set_ref_gateway(bool, host, port, pwd)` | Connette un client monitor in background a un gateway BTicino di riferimento per confronto live. |
| `own_server_set_deep_log(bool, log_path, ht_path, whos, excl, btgw, ht)` | Configura il Deep Frame Logging raw filtrato e con timestamp. |
| `own_server_set_frame_cb(cb, ctx)` | Registra la callback WebSocket per lo stream live dei frame. |
| `own_server_log_event(proto, dir, raw, note)` | Inserisce un evento nel ring-buffer, nella callback live e nel deep log. |
| `own_server_get_recent_frames(after_seq, out, max)` | Legge i frame recenti dal ring-buffer interno. |
| `own_server_inject_own(own_frame)` / `own_server_inject_scs(frame)` | Iniezione thread-safe dalla Web GUI / HomeTouch verso bus e server. |
| `own_server_get_stats(out)` | Restituisce i contatori `own_server_stats_t` (pacchetti TX/RX, client, errori). |

---

## 5. Motore di Traduzione e Contesto Stateful (`src/scs_translator.c`, `src/translators/`)

### 5.1 Funzioni Core

- `bool own_to_scs(const own_frame_t *in, own_to_scs_result_t *out)` — instrada `in->who` verso la funzione `translate_who*()` dedicata; popola `out->frames[]` e/o `out->handled_locally` + `out->local_reply` / `out->local_event`.
- `bool scs_to_own(const scs_frame_t *in, char *out_own, size_t out_cap)` — traduzione stateless tramite `scs_std_to_own()` (7 byte) o `scs_ext_to_own()` (11 byte).
- `void scs_tx_ctx_init(scs_tx_ctx_t *ctx)` / `scs_tx_ctx_record(ctx, own, scs)` / `scs_to_own_ctx(ctx, in, out_own, out_cap)` — livello di correlazione stateful TX/RX (`SCS_CTX_CAP = 32`).

### 5.2 Gestori Stateful in `scs_to_own_ctx`

1. **`who3_f521_try_handle` (`who3_f521_ctx_t`):** Correlazione tra richieste `AA 00 16 <reg>` e risposte `AA 00 19 <reg>` + `AA 00 1A <val>` per `*#3##`, `*#3*#N##` (bitmask 8 carichi) e `*#3*10*0..4##` (tensione, corrente, potenza 16-bit, energia 32-bit).
2. **`who18_f521_try_handle` (`who18_f521_ctx_t`):**
   - Riassembla gli stream multi-frame `D1/D2 <addr> <sys=x2> 35` (header `0x81..0x9F` + continuazioni `0xA0..0xBF`) per `DIM 51..58`, `52#YY#M`, `511#M#D`, `512#M`, `513#M`, `514#M` e flusso continuo `510`.
   - Deduplica ritrasmissioni `0xA0` entro 500 ms (`last_a0_*`) e gestisce i broadcast back-to-back dell'F521 dove `0x15` (`DIM 51`) è seguito entro 2000 ms da un `0xA0` per `0x17` (`DIM 53`).
   - Sopprime il fallback a 16-bit troncato dopo aver osservato un valore a 32-bit `> 65535` (`who18_has_seen32_gt16`).
3. **`who22_rds_try_handle` (`who22_rds_ctx_t`):** Riassembla gli stream RDS WHO=22 `D1/D2/D5 <mp> 8x 35`.
4. **`who16_rds_try_handle` (`who16_rds_ctx_t`):** Riassembla gli stream RDS WHO=16 `D1 <src> F8 35` (da `loc2=0x01, loc3=0xC0, cmd=0x02` al terminatore `arg=0x04` -> `*#16*10<src>*8*...##`).
5. **`who6_8_try_handle` (`who6_8_ctx_t`):** Gestisce frame Intercom `WHO=6/8` a 12 bit (`0..4095`, `(cmd & 0xF0) == 0x60`), deduplica ritrasmissioni entro `100 ms`, assorbe il selettore `0x98 + 0xA0` (`<= 500 ms`) e accoppia `0xB0 + 0x91` (`<= 2000 ms`) in `*8*1#<caller>*<callee>##`.

### 5.3 Matrice Tecnica Completa `WHO` / `WHAT` / `DIM`

| WHO | Comandi `WHAT` | `DIM` Lettura/Scrittura | Frame SCS Principali (TX/RX) |
| :--- | :--- | :--- | :--- |
| **`0`** | `1..32`, `40/41/42#1..31`, `40/41` | — | `0x1C 0x80..0x8F`, `0x20` |
| **`1`** | `0` (OFF), `1` (ON), `0#spd`/`1#spd`, `2..10` (dim 10..100%), `11..18` (timer), `20..29` (lampeggio), `30/31` (`30#step#spd`), `33#0/1` (polarità), `34/39` (presenza `0x1D`), `50#1..15` | `1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14` (DALI2 DT8 / Tunable White `0x0B`, RGB/HSV/lux `0x15/10/16/17/07/0C`) | Std `0x12/15/1B/1D`; Ext `D1/D2/D5 ... 42/43` + `EC/E4` multi-bus |
| **`2`** | `0` (Stop), `1` (Su), `2` (Giù), `10..15` + bit priorità (`11#pos#pri#tp`, `12`, `13`, `14`, `15#N`) | `10, 11, 12, 13, 20, 21` (posizione `0..100`, lamelle, priorità, preset) | Std `0x12` (`08/09/0A`); Ext `42/43 09` + `D5 <bus><grp> 31` |
| **`3`** | `0..3` (numerico `0..255` o `#1..#8`), stato `*#3##`, `*#3*#1..8##` | `10*0..4` (`*#3*10*dim##`) | `9B <w> 12`, `B7 <1..8> 13`, `AA 00 16 14/13/12/10/11/06..09` + `19/1A` |
| **`4`** | `0..3` (modo), `102/103/111/202/203/211/302/303/311` (centrale), `115/215/315`, `26/27/31/39`, `3000..33000` (split `3#Z#N`), `40..45` | `0, 2, 3, 4, 5, 7, 8, 11, 12, 13, 14, 16, 17, 18, 20, 21, 29, 30, 31, 32, 60` | `C0..C5`, `D1/D2 ... 03`, `B4` sonde temp, `loc1=0x34` |
| **`5`** | `0..3`, `36#<PIN5>` (disarmo), `50#<PIN5>#<8zone>` (armo), RX `11..18` | Stato `*#5*#N##` | `C1 CD 42/4A/4B/4C`, `B0/B4/B6/B7`, `D1 C1 04 03/04` |
| **`6` & `8`** | `0, 1, 9..12, 19..24, 31, 32` (12-bit `0..4095`; attuatori `actuator` `lock`/`aux`, pairing chiamate, ciclica telecamere, senza A/V) | — | `95/96/98/9E/A0/A6/B0/B2/B3/B4/B5/B6/BD` `(cmd & 0xF0) == 0x60` + `EC/E4` |
| **`9`** | `0..3`, `1..9` | — | `0x12`, `EC` multi-bus `#4#<bus>` |
| **`13`** | `29`, `35` (locale) | `0, 1, 22` (Ora, Data, DataOra), `10..17` (info locali gateway) | RTC locale + `D2 00 09 06/07` (`who13_build_datetime_frames`) |
| **`14`** | `0` (Sblocca `0x00`), `1` (Blocca `0xFF`) | — | Ext `42 14 00 00 00/FF` + `#4#<bus>` |
| **`15`** | `0..31` (modi `0..7` via `cmd=0x11`), `0..255` | — | Std `cmd=0x11` / RX CEN |
| **`16`** | `0, 3, 13, 23, 30, 40, 53, 101, 102`, `1001..1615`, `5001..5116`, `6001..6115` | `1, 5, 6, 7, 8, 9, 10, 11` | `9x/Ax/Bx 8x`, `D1 <S> F8 32/34/35`, `DC 00 F8 34` |
| **`18`** | `57, 71..75` (attuatori/reset) | `51..59, 72, 74, 75, 113, 210..215, 510, 511..517, 1200` | `D1/D2 <addr> <sys> 32/33/34/35` + `who18_autoupdate_tick` |
| **`22`** | `0..59` (`18#1..4`, `19..30`, `33#S`, `36..43`, `44..53`, `55..59`) | `1..6, 8, 11, 12, 13, 17..20` | `9x/Ax/Bx 8x`, `D1/D2/D5 ... 33/35/38` |
| **`25`** | `11..15` (IR), `21..28` (CEN+ `0..2047`), `31/32` (Contatti `3xx`) | `*#25*3xx##` | `B2 90..97`, `B1 93..97`, `B4 90..92`, `#4#<bus>` |
| **`10xx`** | `1000..1027` (`WHO 1001, 1004, 1013, 1027` + generico) | `0..14, 20..23, 30..38, 40, 60..64, 90` | `KeyObjTr`, `PptTr`, `DiagIdTr`, `DiagTermoTr`, `loc1=0x02/03/04/43/44` |

---

## 6. Bridge HomeTouch 3488 (`include/hometouch_server.h`, `src/hometouch_server.c`)

- **Trasporto:** OpenSSL TLS (`:8080`, certificato self-signed in memoria oppure `tls_cert`/`tls_key`) + WebSocket RFC 6455 + mDNS `_netcom._tcp.local.` (`UDP 5353`).
- **API C:** `hometouch_server_start`, `hometouch_server_stop`, `hometouch_pop_own_cmd`, `hometouch_on_own_event`, `hometouch_web_control_device`, `hometouch_web_control_alarm`.
- **Metodi JSON-RPC Gestiti:**
  - **Gateway & Topologia:** `gateway.getSalt`, `gateway.setAuth`, `gateway.getInfo`, `gateway.getConfiguration`, `gateway.getFloorsRoomsConfiguration`, `plant.getTopology`
  - **Luci & Automazione:** `light.getSync`, `light.onSync`, `light.setStatus`, `light.setLevel`, `automation.getSync`, `automation.setAction`
  - **Termoregolazione:** `thermostat.getSync`, `thermostat.setMode`, `thermostat.setModeManual`, `thermostat.setSetPoint`, `thermoCentralUnit.getProgramList`, `thermoCentralUnit.setFunction`, `thermoCentralUnit.setMode`, `thermoCentralUnit.setModeManual`
  - **Media Player (collegati ad HA):** `player.getSync`, `player.onSync`, `player.getStatus`, `player.setStatus`, `player.getVolume`, `player.setVolume`, `player.getMute`, `player.setMute`, `player.getSource`, `player.getInfoPlay`
  - **Allarme & Sensori (collegati ad HA):** `centralUnit.getSync`, `centralUnit.onSync`, `centralUnit.getAlarmed`, `centralUnit.getDiagnostic`, `centralUnit.getScenes`, `partition.getSync`, `partition.onSync`, `partition.getStatus`, `partition.setStatus`, `partition.getAlarmed`, `sensor.getSync`, `sensor.onSync`, `sensor.getStatus`, `sensor.getBypass`, `sensor.setBypass`
  - **Scenari:** `scene.setStatus`

---

## 7. Web GUI Studio e Launcher Win32 (`src/web_gui.c`, `src/win_launcher.c`)

### 7.1 Endpoint REST & WebSocket (`src/web_gui.c`)

- `GET /` & upgrade WebSocket (stream live `own_frame_log_entry_t` tramite `on_own_frame_cb`)
- `GET /api/state` — stato runtime del gateway, dispositivi HomeTouch e stato allarme
- `GET /api/stats` — contatori pacchetti/client (`own_server_get_stats`)
- `GET /api/config` & `POST /api/config` — lettura/aggiornamento/salvataggio `config.yaml` (`apply_and_save_config_json`)
- `POST /api/send/own` — inietta un frame OpenWebNet (`own_server_inject_own`)
- `POST /api/send/scs` — inietta un frame SCS esadecimale (`parse_hex_scs_frame` + `own_server_inject_scs`)
- `POST /api/control/device` & `POST /api/control/alarm` — controllo entità HomeTouch/HA dalla Web GUI
- `GET /api/ha/entities` — recupera la lista entità di Home Assistant per la mappatura
- `POST /api/verbose` & `POST /api/unknown_log` — attiva/disattiva i flag a runtime
- `GET /api/deep_log`, `POST /api/deep_log/clear`, `GET /api/deep_ht_log`, `POST /api/deep_ht_log/clear`
- `GET /api/vct` (parametri query: `limit`, `offset`, `type`, `unit`, `from_ms`, `to_ms`), `POST /api/vct/clear`, `POST /api/vct/open_lock` (con push WS live `{"type":"vct_update"}` tramite `web_gui_notify_vct()`)

### 7.2 Launcher Win32 (`include/win_launcher.h`)

`win_launcher_show_dialog()`, `win_launcher_show_running_window()`, `win_launcher_error_box()`.

---

## 8. Schema `config.yaml` (`gateway_config.h`) e Suite di Test (`tests/`)

### 8.1 Chiavi `config.yaml`

- `gateway`: `bind`, `port`, `password`, `password_file`, `serial_device`, `dry_run`, `verbose`, `max_clients`, `unknown_log`, `unknown_log_path`, `deep_log`, `deep_log_path`, `deep_log_ht_path`, `deep_log_whos`, `deep_log_exclude_whos`, `deep_log_include_btgw`, `deep_log_include_ht`, `ref_gateway_enabled`, `ref_gateway_host`, `ref_gateway_port`, `ref_gateway_password`
- `web_gui`: `enabled`, `port`, `password`
- `homeassistant`: `url`, `token`, `token_file`, `poll_sec`
- `mqtt`: `enabled`, `host`, `port`, `username`, `password`, `client_id`, `topic_prefix`, `discovery_prefix`
- `vct`: `enabled`, `max_events`, `retention_days`, `db_path`, `ha_last_event_entity`, `units[]` (`address`, `name`, `kind`, `cmd_mode`, `has_lock`, `ha_entity`, `ha_lock_entity`)
- `hometouch`: `enabled`, `port`, `installer_code`, `device_id`, `firmware_version`, `plant_name`, `mdns`, `max_clients`, `tls_cert`, `tls_key`, `thermo_sys_id`, `floors[]`, `rooms[]`, `devices[]`, `scenes[]`, `alarm`

### 8.3 Moduli Intercom (`vct_db`, `vct_service`, `mqtt_client`)

- **`include/vct_db.h`, `src/vct_db.c`:** Database SQLite3 thread-safe in modalità WAL (`vct_events`: `id`, `ts_ms`, `type`, `src_addr`, `dst_addr`, `message`, `raw_own`) con indici su `ts_ms`, `type`, `src_addr`, `dst_addr`, pruning per retention e query JSON paginate.
- **`include/vct_service.h`, `src/vct_service.c`:** Macchina a stati Intercom (`idle`/`ringing`/`calling`/`in_call`), attribuzione sessione apertura serratura, supporto attuatori `WHO=6` standalone (`lock` `10/23` o `aux` `12/11`), MQTT Discovery e callback di notifica WebSocket `vct_update`.
- **`include/mqtt_client.h`, `src/mqtt_client.c`:** Client MQTT 3.1.1 minimale in C puro (POSIX/WinSock, zero dipendenze esterne) con reconnect automatico, keepalive `PINGREQ`, LWT availability, publish/retain QoS 0 e subscribe QoS 0.

### 8.2 Verifica Automatica (`Makefile`)

Eseguendo `make -B all test asan && make clean`:
- `./test_gateway` — unit test per parser, HMAC, `WHERE`, tutti i traduttori `WHO` e contesti RX stateful
- `./test_roundtrip_stress` — stress test round-trip da 1000 cicli
- `tests/test_tcp_hmac.py` — test E2E TCP live + HMAC `*98*2##` + rate-limiting
- `tests/test_pty_scsgate.py` — test E2E su pseudo-TTY del framing seriale SCSGate e init `@`
- `tests/test_hometouch_wss.py` — test E2E HomeTouch HTTPS/WSS + YAML
- `./test_gateway_asan` — intera suite unit compilata con `-fsanitize=address,undefined`
