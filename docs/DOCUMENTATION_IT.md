# OpenOwnGateway — Documentazione Completa Configurazione e Parametri (IT)

*(For the English version, see [DOCUMENTATION_EN.md](DOCUMENTATION_EN.md) — Per i dettagli interni sul codice, vedi [CODE_ARCHITECTURE_IT.md](CODE_ARCHITECTURE_IT.md))*

Questa documentazione spiega **tutti i parametri** di OpenOwnGateway, **dove** vanno inseriti, **come** vanno compilati, come scegliere e collegare l'hardware SCSGate e come configurare la sezione `hometouch:` (sia per il pannello **HomeTouch 3488** sia per controllare i dispositivi dalla **Web GUI**).

---

## 1. Principio Fondamentale: Cosa Serve Davvero Configurare?

> **Importante:** Per il funzionamento base di **OpenOwnGateway** come gateway **OpenWebNet ↔ SCSGate** (`TCP :20000`), **NON devi dichiarare nessun dispositivo** nel file `config.yaml`.
>
> OpenOwnGateway è un **traduttore trasparente** tra il protocollo OpenWebNet e il bus fisico SCS: qualsiasi client OpenWebNet (es. Home Assistant `myhome`, OpenHAB, MyHOME Suite) può inviare e ricevere comandi per tutti gli indirizzi `WHERE` senza doverli censire nel gateway.
>
> La sezione `hometouch:` (`floors`, `rooms`, `devices`, `scenes`, `alarm`) va compilata **solo** se:
> 1. Possiedi un pannello **BTicino HomeTouch 3488** (che al momento della sincronizzazione richiede la mappa completa dei dispositivi, sia SCS puri sia Home Assistant); **oppure**
> 2. Vuoi vedere e comandare comodamente i dispositivi anche dalla **Web GUI** integrata (`:8088`).

---

## 2. Dove si Inseriscono i Parametri

I parametri possono essere impostati in quattro punti (in ordine crescente di priorità):

1. **File YAML principale (`config.yaml`):**
   - Linux / Windows: passato con `-c config.yaml` (partendo da `examples/gateway.example.yaml`).
   - Add-on Home Assistant: salvato di default in `/homeassistant/openowngateway/config.yaml` (creato automaticamente al primo avvio se mancante).
2. **Scheda Configurazione dell'Add-on Home Assistant:**
   - `config_file`, `serial_device`, `dry_run`, `verbose` — passati come opzioni di avvio al container (`run.sh`).
3. **Flag da riga di comando (CLI) — sovrascrivono `config.yaml` all'avvio:**
   - `-c <percorso>` (file YAML), `-b <ip>` (`gateway.bind`), `-p <porta>` (`gateway.port`), `-d <dev>` (`gateway.serial_device`), `-n` (`dry_run: true`), `-v` (`verbose: true`), `-w <pwd>` (`gateway.password`).
4. **Web GUI Studio (`http://<ip>:8088` o Ingress di HA):**
   - Permette di modificare e salvare `config.yaml` direttamente dal browser (`GET/POST /api/config`) e di attivare/disattivare `verbose` e `unknown_log` a runtime.

> **Sicurezza:** Non pubblicare mai `config.yaml` con password o token in chiaro. Su Linux/HA usa sempre `password_file` e `token_file`.

---

## 3. Scelta e Impostazione di `gateway.serial_device` (Hardware)

| Hardware | Dove e Come Collegarlo | Valore da inserire in `serial_device` |
| :--- | :--- | :--- |
| **SCSGate USB** | Collegamento diretto a una porta USB del PC, Raspberry Pi o in passthrough alla VM Home Assistant. | Linux/HA: `/dev/serial/by-id/...` (consigliato) oppure `/dev/ttyUSB0`<br>Windows: `COM3` (verifica in Gestione Dispositivi) |
| **SCSGate Rasby (GPIO Raspberry Pi)** | Innesto diretto sul connettore GPIO a 40 pin del Raspberry Pi (`TXD/RXD/GND`). Disabilitare la console seriale Linux con `sudo raspi-config` -> *Interface Options* -> *Serial Port* (Login shell: **No**, Hardware: **Yes**). | `/dev/serial0` oppure `/dev/ttyAMA0` |
| **SCSGate Rasby (su PC / Mini-PC / VM con UART-USB)** | Collegare un adattatore USB-TTL (`FT232RL`, `CP2102`, `CH340`): `TX` adattatore -> `RX` Rasby, `RX` adattatore -> `TX` Rasby, `GND` -> `GND` (+ alimentazione come da specifica scheda). | Linux/HA: `/dev/ttyUSB0` oppure `/dev/serial/by-id/...`<br>Windows: `COMx` |
| **`esp_scsgate` (In arrivo a breve)** | Bridge Wi-Fi / TCP di Guido Pagani. **Il supporto verrà inserito a breve** in una prossima release. | *(Non ancora attivo; per ora usare USB/UART)* |

---

## 4. Sezione `gateway:` — Tutti i Parametri

```yaml
gateway:
  bind: "0.0.0.0"
  port: 20000
  password: "changeme123"
  # password_file: "/homeassistant/openowngateway/own_pwd.txt"
  serial_device: "/dev/ttyUSB0"
  dry_run: false
  verbose: false
  max_clients: 16
  unknown_log: false
  unknown_log_path: "unknown_frames.log"
  deep_log_enabled: false
  deep_log_path: "/homeassistant/openowngateway/deep_frames.log"
  deep_log_ht_path: "/homeassistant/openowngateway/deep_ht.log"
  deep_log_whos: ""
  deep_log_exclude_whos: ""
  deep_log_include_btgw: false
  deep_log_include_ht: false
  ref_gateway_enabled: false
  ref_gateway_host: ""
  ref_gateway_port: 20000
  ref_gateway_password: ""
```

| Parametro | Tipo e Valori | Dove / Come si Usa |
| :--- | :--- | :--- |
| `bind` | `"0.0.0.0"` o `"127.0.0.1"` | `"0.0.0.0"` accetta connessioni da tutta la LAN (password **obbligatoria**). `"127.0.0.1"` solo locale (nessuna password richiesta). |
| `port` | `1..65535` (default `20000`) | Porta TCP per i client OpenWebNet. |
| `password` | Alfanumerica `1..30` car. | Password per autenticazione HMAC-SHA256 `*98*2##`. Obbligatoria se `bind` != `"127.0.0.1"`. |
| `password_file` | Percorso file | Alternativa consigliata a `password`: legge la password da un file di testo separato. |
| `serial_device` | Percorso / `COMx` | Porta seriale del tuo SCSGate (vedi Sezione 3). |
| `dry_run` | `true` / `false` | `true`: avvia senza aprire la seriale (per test di traduzione o per usare solo HomeTouch/HA). |
| `verbose` | `true` / `false` | `true`: stampa su console/log add-on ogni frame OWN e SCS tradotto. |
| `max_clients` | Intero (default `16`) | Numero massimo di client TCP OpenWebNet simultanei (Command + Monitor). |
| `unknown_log` | `true` / `false` | `true`: salva su file ogni frame SCS non riconosciuto con i 5 frame locali e `BT_GW` precedenti/successivi. |
| `unknown_log_path` | Percorso file | File di destinazione per `unknown_log` (default `"unknown_frames.log"`). |
| `deep_log_enabled` | `true` / `false` | `true`: salva su file i frame raw OWN/SCS con timestamp per diagnostica e Web GUI. |
| `deep_log_path` | Percorso file | File del log deep OWN/SCS (consultabile via `/api/deep_log`). |
| `deep_log_ht_path` | Percorso file | File del log deep HomeTouch 3488 WSS/RPC (consultabile via `/api/deep_ht_log`). |
| `deep_log_whos` | Lista (es. `"1,4,18"`) | Whitelist di WHO da registrare nel `deep_log`. Vuoto = tutti i WHO. |
| `deep_log_exclude_whos` | Lista (es. `"13,18"`) | Blacklist di WHO da escludere dal `deep_log`. |
| `deep_log_include_btgw` | `true` / `false` | `true`: include nel `deep_log` i frame dal gateway BTicino di riferimento. |
| `deep_log_include_ht` | `true` / `false` | `true`: include gli eventi HomeTouch nel `deep_log`. |
| `ref_gateway_enabled` | `true` / `false` | `true`: apre una sessione Monitor verso un gateway BTicino ufficiale per confronto live. |
| `ref_gateway_host` | IP stringa | Indirizzo IP del gateway BTicino di riferimento (es. `"192.168.1.50"`). |
| `ref_gateway_port` | `1..65535` (default `20000`) | Porta TCP del gateway BTicino di riferimento. |
| `ref_gateway_password` | Stringa | Password OpenWebNet del gateway BTicino di riferimento. |

---

## 5. Sezione `web_gui:` — Web GUI Studio

```yaml
web_gui:
  enabled: true
  port: 8088
  password: ""
```

- `enabled` (`true`/`false`): abilita la Web GUI HTTP/WebSocket (`http://<ip-gateway>:8088` e pannello Ingress di Home Assistant).
- `port` (`1..65535`, default `8088`): porta HTTP + WebSocket.
- `password` (stringa): password opzionale di accesso alla Web GUI (`""` = nessun login richiesto).

---

## 6. Sezione `homeassistant:` — Collegamento a Home Assistant

Questa sezione collega OpenOwnGateway alle API REST di Home Assistant e va configurata se vuoi gestire o visualizzare **entità Home Assistant** dentro **HomeTouch 3488** o nella **Web GUI** (es. allarme, media player, termostati o scenari collegati ad HA):

```yaml
homeassistant:
  url: "http://192.168.1.100:8123"
  token_file: "/homeassistant/openowngateway/ha_token.txt"
  # token: "eyJ..."
  poll_sec: 2
```

- `url`: URL HTTP/HTTPS base di Home Assistant (senza `/` finale).
- `token` / `token_file`: Long-Lived Access Token creato in HA (**Profilo -> Sicurezza -> Token di accesso a lunga durata**). Consigliato `token_file`.
- `poll_sec` (default `2`): intervallo in secondi del polling REST verso HA per sincronizzare lo stato delle entità.

---

## 7. Sezione `hometouch:` — Topologia Impianto, Dispositivi, Scenari e Allarme

Questa sezione va configurata **se possiedi un pannello HomeTouch 3488** (anche se usi solo dispositivi SCS sul bus senza Home Assistant!) oppure se desideri avere i dispositivi elencati e controllabili nella **Web GUI**.

> **Regola fondamentale sul formato YAML:** Nel parser (`gateway_config.c`), `floors` → `rooms` → `devices` usano una **gerarchia basata sull'indentazione**. Le `rooms:` sotto un piano appartengono a quel piano; i `devices:` sotto una stanza appartengono a quella stanza.

### 7.1 Parametri Server HomeTouch (`hometouch:`)

| Parametro | Default | Descrizione |
| :--- | :--- | :--- |
| `enabled` | `false` | Abilita il server HTTPS/WSS (`:8080`) + mDNS per HomeTouch 3488. |
| `port` | `8080` | Porta HTTPS/WSS attesa dal HomeTouch 3488. |
| `installer_code` | `"123456"` | Codice installatore da inserire sul pannello HomeTouch 3488 durante l'associazione. |
| `device_id` | `"000139c1"` | ID server MHS1 emulato (lascia `"000139c1"`). |
| `firmware_version` | `"3.87.13"` | Versione firmware dichiarata al HomeTouch 3488. |
| `plant_name` | `"Home"` | Nome impianto mostrato sul display HomeTouch. |
| `mdns` | `true` | Annuncia `_netcom._tcp.local.` su UDP `5353` per la scoperta automatica da parte del pannello (richiede `host_network: true` su HA). |
| `max_clients` | `8` | Numero massimo di connessioni WSS simultanee. |
| `tls_cert` / `tls_key` | `""` | Percorsi PEM opzionali; se omessi viene generato automaticamente un certificato self-signed in memoria. |

### 7.2 Come Funzionano i Vari Dispositivi in `devices:` e `scenes:`

I dispositivi dichiarati in `hometouch:` si dividono in **tre categorie architetturali diverse** rispetto a come comunicano con il HomeTouch 3488:

1. **Attuatori (Luci, Tapparelle) e Misuratori/Centrali Energia (`light`, `automation`, `energy`) — SOLO `address` (`WHERE`) sul bus SCS:**
   - Il HomeTouch 3488 dialoga con questi dispositivi **direttamente sul bus SCS** usando il loro indirizzo fisico.
   - Vanno quindi configurati **esclusivamente** indicando `address` (`WHERE`) affinché vengano esposti nella mappa di sistema; **non** sono personalizzabili con `ha_entity`.
   - `device: "light"` → `type: "Light ON/OFF"` oppure `"Light Dimmer"`, `address: "11"` (es. `A+PL`).
   - `device: "automation"` → `type: "Shutter"`, `address: "21"`.
   - `device: "energy"` → `type: "Energy Meter"` oppure `"Energy Central Unit"`, `address: "52"` (`51..59`).

2. **Termostati (`thermostat`) e Scenari (`scenes`) — Doppio supporto: Bus SCS (`address`/`own_cmd`) OPPURE entità Home Assistant (`ha_entity`):**
   - Questi comandi non passano direttamente dal HomeTouch al bus: il HomeTouch 3488 li chiede esplicitamente al gateway.
   - **Modalità Bus SCS:** se configuri solo `address` (es. zona `1..99` per `thermostat`, o `address` / `own_cmd` per `scenes`), OpenOwnGateway gestisce i dispositivi reali sul bus SCS su richiesta del HomeTouch.
   - **Modalità Home Assistant:** se inserisci `ha_entity` (es. `climate.termostato_sala` o `scene.buonanotte`), OpenOwnGateway usa e comanda l'entità Home Assistant corrispondente al posto del bus.
   - `device: "thermostat"` → `type: "ThermostatStandAlone"`, `address: "1"` (e opzionale `ha_entity`).
   - `scenes:` → `id`, `name`, `address`, opzionale `own_cmd` (es. `"*15*01*11##"`) o `ha_entity`.

3. **Player Multimediali (`player`) e Sistema Allarme (`alarm`) — SOLO entità Home Assistant (non su bus SCS):**
   - Anche questi vengono richiesti dal HomeTouch 3488 al gateway, ma **non sono implementati come dispositivi bus SCS**: funzionano **esclusivamente tramite entità Home Assistant** (`ha_entity` e campi collegati).
   - `device: "player"` → `type: "Player"`, `address: "1"`, `ha_entity: "media_player.soggiorno"`.

### 7.3 Come Configurare l'Allarme (`hometouch.alarm`) nel Dettaglio

La sezione `alarm:` mappa un impianto di allarme Home Assistant (`alarm_control_panel.*` + sensori `binary_sensor.*`) sull'interfaccia allarme del HomeTouch 3488:

- **`enabled` (`true`/`false`):** abilita l'esposizione della centrale allarme verso il HomeTouch 3488.
- **`pin` (stringa):** gestisce la verifica del codice inserito dall'utente sul tastierino del HomeTouch (**il HomeTouch 3488 richiede un PIN di 6 cifre**, es. `"123456"`):
  - Se `pin: ""` (vuoto), qualunque PIN viene accettato.
  - Se imposti un codice a 6 cifre (es. `"123456"`), il gateway verifica che il PIN digitato sul HomeTouch corrisponda prima di inviare il comando di inserimento/disinserimento ad HA.
  - Puoi anche indicare **più PIN validi a 6 cifre** separati da spazio, virgola `,` o punto e virgola `;` (es. `"123456,654321"`).
- **`central_unit:` (Stato e guasti binari della centrale):**
  *(Nota: il HomeTouch 3488 non espone sensori numerici, ma solo indicatori binari di anomalia/corretto funzionamento: `powerFault`, `batteryFault`, `gsmFault`)*:
  - `id`, `name`: identificativo e nome visualizzato sul HomeTouch.
  - `ha_entity`: entità `alarm_control_panel.*` principale su Home Assistant.
  - `power_entity`: `binary_sensor.*` alimentazione rete (`off` = guasto rete 220V `a_noPowerSupply`).
  - `battery_entity`: `binary_sensor.*` batteria bassa/guasta centrale (`on` = guasto batteria `d_lowBattery`).
  - `gsm_entity`: `binary_sensor.*` stato modulo GSM (`off` = guasto GSM `f_koGsm`).
- **`partitions:` (Zone / Aree dell'allarme):**
  - Ogni voce rappresenta una partizione/zona indipendente visibile sul HomeTouch (`id`, `name`).
  - `ha_entity`: entità `alarm_control_panel.*` della zona/partizione (stati mappati automaticamente: `disarmed`, `arming`/`pending` → `delayed armed`, `armed*` → `armed`, `triggered` → `armed` + allarme attivo).
  - `alarm_entity`: `binary_sensor.*` opzionale che segnala l'allarme in corso per la zona.
- **`sensors:` (Sensori / Contatti / Zone fisiche):**
  - Servono a mostrare sul HomeTouch lo stato di ogni singolo sensore (porta, finestra, volumetrico) ed escluderlo (bypass):
  - `id`, `name`: identificativo e nome del sensore.
  - `ha_entity`: `binary_sensor.*` principale (apertura/rilevamento: `on` = `"alarm"`, `off` = `"normal"`).
  - `problem_entity`: `binary_sensor.*` opzionale sabotaggio/manomissione (`on` = `"tamper"`).
  - `battery_entity`: `binary_sensor.*` opzionale batteria scarica sensore (`on` = attiva il flag binario `d_lowBattery` sulla centrale; il 3488 supporta solo stati binari).
  - `battery_level_entity`: `sensor.*` opzionale percentuale batteria su HA (se `< 20%`, viene convertito nel flag binario `d_lowBattery` verso il 3488, poiché il 3488 non visualizza percentuali numeriche).
  - `bypass_entity`: `switch.*` o `input_boolean.*` opzionale per abilitare il pulsante di **esclusione (bypass)** del sensore direttamente dal pannello HomeTouch.

### 7.4 Esempio Completo `hometouch:`

```yaml
hometouch:
  enabled: true
  port: 8080
  installer_code: "123456"
  device_id: "000139c1"
  firmware_version: "3.87.13"
  plant_name: "Casa Mia"
  mdns: true
  max_clients: 8

  floors:
    - id: "floor_0"
      name: "Piano Terra"
      number: 0
      rooms:
        - id: "room_living"
          name: "Soggiorno"
          devices:
            - id: "light_living"
              name: "Luce Principale"
              device: "light"
              type: "Light ON/OFF"
              address: "11"
            - id: "dimmer_sofa"
              name: "Dimmer Divano"
              device: "light"
              type: "Light Dimmer"
              address: "12"
            - id: "shutter_living"
              name: "Tapparella Finestra"
              device: "automation"
              type: "Shutter"
              address: "21"
            - id: "thermo_living"
              name: "Termostato Soggiorno"
              device: "thermostat"
              type: "ThermostatStandAlone"
              address: "1"
              # ha_entity: "climate.soggiorno"  # Opzionale: usa HA invece del bus
            - id: "energy_main"
              name: "Contatore Generale"
              device: "energy"
              type: "Energy Meter"
              address: "52"
            - id: "player_living"
              name: "Diffusione Soggiorno"
              device: "player"
              type: "Player"
              address: "1"
              ha_entity: "media_player.soggiorno"   # Solo entità HA

  scenes:
    - id: "1"
      name: "Esco di Casa"
      address: "1"
      own_cmd: "*15*01*11##"
      # ha_entity: "scene.esco_di_casa"         # Opzionale: usa scena HA invece del bus

  alarm:
    enabled: true
    pin: "123456,654321"
    central_unit:
      id: "cu_1"
      name: "Allarme Casa"
      ha_entity: "alarm_control_panel.allarme_casa"
      power_entity: "binary_sensor.allarme_rete"
      battery_entity: "binary_sensor.allarme_batteria"
      gsm_entity: "binary_sensor.allarme_gsm"
    partitions:
      - id: "part_1"
        name: "Zona Giorno"
        ha_entity: "alarm_control_panel.zona_giorno"
        alarm_entity: "binary_sensor.allarme_zona_giorno"
    sensors:
      - id: "sens_1"
        name: "Porta Ingresso"
        ha_entity: "binary_sensor.porta_ingresso"
        problem_entity: "binary_sensor.porta_ingresso_sabotaggio"
        battery_entity: "binary_sensor.porta_ingresso_batteria"
        battery_level_entity: "sensor.porta_ingresso_livello_batteria"
        bypass_entity: "switch.porta_ingresso_esclusione"
```

---

## 8. Connessione dei Client OpenWebNet

Nel tuo client OpenWebNet (es. integrazione `myhome` / `openwebnet` su Home Assistant, OpenHAB, ecc.):
- **Host:** IP di OpenOwnGateway (es. `192.168.1.207`, oppure `127.0.0.1` se gira sullo stesso host HA)
- **Porta:** `20000` (`gateway.port`)
- **Password:** valore esatto di `gateway.password` (o `password_file`)
- **Modello gateway:** seleziona **Gateway OpenWebNet Generico** (se richiesto).

> **Nota sul campo `WHEN`:** Il campo opzionale `WHEN` del protocollo OpenWebNet (`*WHO*WHAT*WHERE*WHEN##`) **non è implementato**.

---

## 9. Intercom / Videocitofonia (`vct:`), Database SQLite & MQTT Discovery (`mqtt:`)

> **⚠️ Avviso Hardware (`F422`):** I bus **SCS Automazione** e **SCS Videocitofonia (A/V)** **non vanno mai accoppiati o collegati direttamente tra loro**. Per interfacciarli è obbligatorio usare un'interfaccia **BTicino `F422`** opportunamente configurata.
>
> **⚠️ Avviso Privacy & Disclaimer:** Il bus SCS 2-fili è un mezzo condiviso: l'interfaccia Intercom (`WHO=6/8`) riceve tecnicamente la segnalazione di **tutte le chiamate in transito sul segmento di bus** a cui è collegata. L'autore **non si assume alcuna responsabilità** per usi impropri, monitoraggi non autorizzati o violazioni della privacy. Si chiede esplicitamente di **non configurare, registrare o monitorare posti interni (`PI`) che non appartengano a sé stessi** (in particolare in contesti condominiali/condivisi).

Aggiunto nella **v1.0.4**, il modulo opzionale `vct:` gestisce la **segnalazione e gli attuatori** della videocitofonia SCS `WHO=6/8` (chiamate da posti esterni, intercom tra piani, apertura serratura, ciclica telecamere e attuatori `WHO=6` standalone — *non trasporta flussi audio/video*).

### A cosa serve MQTT (Mosquitto broker)
- Le API REST di Home Assistant (`/api/states/<entity_id>`) creano solo entità **temporanee**: senza `unique_id`, non assegnabili alle stanze/aree, che spariscono al riavvio di HA finché non vengono ripubblicate e senza pulsanti nativi.
- Con **MQTT Discovery** (usando l'add-on ufficiale **Mosquitto broker** su HA), OpenOwnGateway **genera automaticamente entità stabili e permanenti** nell'Entity Registry di Home Assistant sotto il dispositivo *OpenOwnGateway Intercom*:
  - `sensor`: **Last Event** (descrizione leggibile + attributi JSON),
  - `binary_sensor`: stato attività per ogni unità (`PE`/`PI`),
  - `binary_sensor` + **`button`** nativo (*Open Lock* / *Trigger*): per ogni unità con `has_lock: true` o `kind: actuator`.
- *Nota:* luci, tapparelle e clima (`WHO=1/2/4`) **non** vengono esportati via MQTT Discovery, così puoi continuare a gestirli tramite integrazioni OpenWebNet dedicate (es. `anotherjulien/MyHome`).

### 9.1 Sezione `mqtt:`
- `enabled` (`bool`, default `false`): abilita il client MQTT 3.1.1 integrato (zero dipendenze esterne).
- `host` (`string`), `port` (`int`, default `1883`): indirizzo del broker (su HA con add-on Mosquitto: `core-mosquitto`).
- `username`, `password`: credenziali opzionali del broker.
- `client_id` (default `"openowngateway"`), `topic_prefix` (default `"openowngateway"`), `discovery_prefix` (default `"homeassistant"`).

### 9.2 Sezione `vct:`
- `enabled` (`bool`, default `false`): abilita modulo Intercom, DB SQLite ed endpoint `/api/vct*`.
- `max_events` (`int`, `16..1000`, default `200`): dimensione pagina predefinita nella tab **Intercom** della Web GUI.
- `retention_days` (`int`, default `5475` = 15 anni, `0` = illimitato): pruning automatico dei record più vecchi all'avvio.
- `db_path` (`string`, opzionale): percorso del file SQLite (default `<config_dir>/intercom_events.db`).
- `ha_last_event_entity` (`string`, opzionale): entità REST di fallback/override per l'ultimo evento.
- `units[]`:
  - `address` (`0..4095`): indirizzo SCS a 12 bit (`0..3999` `PI`, `4000..4095` `PE`, o qualunque indirizzo attuatore `WHO=6`).
  - `name`: nome visualizzato.
  - `kind`: `"pe"` | `"pi"` | `"actuator"`.
  - `cmd_mode`: `"lock"` (`*6*10/*6*23`, default) | `"aux"` (`*6*12/*6*11`).
  - `has_lock` (`bool`): abilita pulsante serratura/trigger per unità `pe`/`pi` (sempre attivo per `actuator`).
  - `ha_entity`, `ha_lock_entity`: entità REST opzionali di fallback/override.
