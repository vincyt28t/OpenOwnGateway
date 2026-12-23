# OpenOwnGateway — Complete Configuration & Parameter Documentation (EN)

*(Per la versione in italiano, vedi [DOCUMENTATION_IT.md](DOCUMENTATION_IT.md) — For source code internals, see [CODE_ARCHITECTURE_EN.md](CODE_ARCHITECTURE_EN.md))*

This documentation explains **every parameter** in OpenOwnGateway, **where** to place it, **how** to fill it in, how to choose and wire your SCSGate hardware, and how to configure the `hometouch:` section (both for the **HomeTouch 3488** panel and for controlling devices from the **Web GUI**).

---

## 1. Core Principle: What Actually Needs to Be Configured?

> **Important:** For basic **OpenOwnGateway** operation as an **OpenWebNet ↔ SCSGate** gateway (`TCP :20000`), **you do NOT need to declare any devices** in `config.yaml`.
>
> OpenOwnGateway is a **transparent translator** between OpenWebNet and the physical SCS bus: any OpenWebNet client (e.g., Home Assistant `myhome`, OpenHAB, MyHOME Suite) can send and receive frames for any `WHERE` address without listing them in the gateway.
>
> The `hometouch:` section (`floors`, `rooms`, `devices`, `scenes`, `alarm`) is needed **only** if:
> 1. You own a **BTicino HomeTouch 3488** panel (which downloads the full device map during sync, for both pure SCS devices and Home Assistant entities); **or**
> 2. You want to view and control devices directly from the built-in **Web GUI** (`:8088`).

---

## 2. Where Parameters Are Configured

Parameters can be set in four places (in increasing order of priority):

1. **Main YAML file (`config.yaml`):**
   - Linux / Windows: passed with `-c config.yaml` (start from `examples/gateway.example.yaml`).
   - Home Assistant Add-on: stored by default at `/homeassistant/openowngateway/config.yaml` (auto-created on first start if missing).
2. **Home Assistant Add-on UI (`Configuration` tab):**
   - `config_file`, `serial_device`, `dry_run`, `verbose` — passed as startup options to the container (`run.sh`).
3. **CLI flags (override `config.yaml` at startup):**
   - `-c <path>` (YAML file), `-b <ip>` (`gateway.bind`), `-p <port>` (`gateway.port`), `-d <dev>` (`gateway.serial_device`), `-n` (`dry_run: true`), `-v` (`verbose: true`), `-w <pwd>` (`gateway.password`).
4. **Web GUI Studio (`http://<ip>:8088` or HA Ingress):**
   - Lets you edit and save `config.yaml` directly from the browser (`GET/POST /api/config`), and toggle `verbose` / `unknown_log` at runtime.

> **Security rule:** Never commit `config.yaml` with plaintext passwords or tokens. On Linux/HA, always prefer `password_file` and `token_file`.

---

## 3. Choosing & Setting `gateway.serial_device` (Hardware)

| Hardware | Where/How to Connect | Value for `serial_device` |
| :--- | :--- | :--- |
| **SCSGate USB** | Plug into USB port on PC, Raspberry Pi, or pass USB through to HA VM. | Linux/HA: `/dev/serial/by-id/...` (recommended) or `/dev/ttyUSB0`<br>Windows: `COM3` (check Device Manager) |
| **SCSGate Rasby (on Raspberry Pi GPIO)** | Mount onto Raspberry Pi 40-pin GPIO UART (`TXD/RXD/GND`). Disable Linux serial login console via `sudo raspi-config` -> *Interface Options* -> *Serial Port* (Login shell: **No**, Hardware: **Yes**). | `/dev/serial0` or `/dev/ttyAMA0` |
| **SCSGate Rasby (on PC / Mini-PC / VM via UART-USB)** | Connect a USB-to-TTL adapter (`FT232RL`, `CP2102`, `CH340`): Adapter `TX` -> Rasby `RX`, Adapter `RX` -> Rasby `TX`, `GND` -> `GND` (+ power per board spec). | Linux/HA: `/dev/ttyUSB0` or `/dev/serial/by-id/...`<br>Windows: `COMx` |
| **`esp_scsgate` (Planned — Coming Soon)** | Wi-Fi / TCP bridge by Guido Pagani. **Support will be added soon** in an upcoming release. | *(Not yet active; use USB/UART for now)* |

---

## 4. `gateway:` Section — Every Parameter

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

| Parameter | Type & Values | Where/How to Use |
| :--- | :--- | :--- |
| `bind` | `"0.0.0.0"` or `"127.0.0.1"` | `"0.0.0.0"` listens on the entire LAN (password **required**). `"127.0.0.1"` listens locally only (no password required). |
| `port` | `1..65535` (default `20000`) | TCP port for OpenWebNet clients. |
| `password` | Alphanumeric `1..30` chars | Password for `*98*2##` HMAC-SHA256 authentication. Required when `bind` != `"127.0.0.1"`. |
| `password_file` | File path | Recommended alternative to `password`: reads the password from a separate text file. |
| `serial_device` | Path / `COMx` | Serial device of your SCSGate (see Section 3). |
| `dry_run` | `true` / `false` | `true`: starts without opening any serial port (useful to test translations or run only HomeTouch/HA). |
| `verbose` | `true` / `false` | `true`: logs every OWN and SCS frame to stdout/add-on log. |
| `max_clients` | Integer (default `16`) | Maximum simultaneous OpenWebNet TCP connections (Command + Monitor). |
| `unknown_log` | `true` / `false` | `true`: logs unmatched SCS frames together with 5 preceding/following local and `BT_GW` frames. |
| `unknown_log_path` | File path | Output file for `unknown_log` (default `"unknown_frames.log"`). |
| `deep_log_enabled` | `true` / `false` | `true`: writes timestamped raw OWN/SCS frames to disk for deep debugging and Web GUI inspection. |
| `deep_log_path` | File path | Output file for deep OWN/SCS log (served at `/api/deep_log`). |
| `deep_log_ht_path` | File path | Output file for deep HomeTouch 3488 WSS/RPC log (served at `/api/deep_ht_log`). |
| `deep_log_whos` | Comma list (e.g. `"1,4,18"`) | Allow-list of WHOs to record in `deep_log`. Empty = all WHOs. |
| `deep_log_exclude_whos` | Comma list (e.g. `"13,18"`) | Exclude-list of WHOs to skip in `deep_log`. |
| `deep_log_include_btgw` | `true` / `false` | `true`: includes frames from the optional reference BTicino gateway in `deep_log`. |
| `deep_log_include_ht` | `true` / `false` | `true`: includes HomeTouch events in `deep_log`. |
| `ref_gateway_enabled` | `true` / `false` | `true`: connects a background Monitor session to an official BTicino gateway for live comparison. |
| `ref_gateway_host` | IP string | IP address of the reference BTicino gateway (e.g. `"192.168.1.50"`). |
| `ref_gateway_port` | `1..65535` (default `20000`) | TCP port of the reference BTicino gateway. |
| `ref_gateway_password` | String | OpenWebNet password of the reference BTicino gateway. |

---

## 5. `web_gui:` Section — Web GUI Studio

```yaml
web_gui:
  enabled: true
  port: 8088
  password: ""
```

- `enabled` (`true`/`false`): enables the HTTP/WebSocket studio (`http://<gateway-ip>:8088` and Home Assistant Ingress panel).
- `port` (`1..65535`, default `8088`): HTTP + WebSocket port.
- `password` (string): optional login password for the Web GUI (`""` = no login prompt).

---

## 6. `homeassistant:` Section — Connecting to Home Assistant

This section connects OpenOwnGateway to Home Assistant's REST API and should be configured if you want to control or display **Home Assistant entities** inside **HomeTouch 3488** or the **Web GUI** (e.g., alarm, media players, HA-backed thermostats or scenes):

```yaml
homeassistant:
  url: "http://192.168.1.100:8123"
  token_file: "/homeassistant/openowngateway/ha_token.txt"
  # token: "eyJ..."
  poll_sec: 2
```

- `url`: base HTTP/HTTPS URL of your Home Assistant instance (without trailing `/`).
- `token` / `token_file`: Long-Lived Access Token created in HA (**Profile -> Security -> Long-Lived Access Tokens**). Using `token_file` is recommended.
- `poll_sec` (default `2`): polling interval in seconds toward HA to sync entity states.

---

## 7. `hometouch:` Section — Topology, Devices, Scenes & Alarm

Configure this section **if you own a HomeTouch 3488 panel** (even if you only have pure SCS bus devices and no Home Assistant!) or if you want your devices listed and controllable in the **Web GUI**.

> **Important YAML Structure Rule:** In `gateway_config.c`, `floors` → `rooms` → `devices` follow **indentation hierarchy**. Rooms under a floor belong to that floor; devices under a room belong to that room.

### 7.1 HomeTouch Server Parameters (`hometouch:`)

| Parameter | Default | Description |
| :--- | :--- | :--- |
| `enabled` | `false` | Enables the HTTPS/WSS (`:8080`) + mDNS server for HomeTouch 3488. |
| `port` | `8080` | HTTPS/WSS port expected by HomeTouch 3488. |
| `installer_code` | `"123456"` | Installer code entered on the HomeTouch 3488 panel during pairing. |
| `device_id` | `"000139c1"` | Emulated MHS1 server ID (leave `"000139c1"`). |
| `firmware_version` | `"3.87.13"` | Firmware version reported to HomeTouch 3488. |
| `plant_name` | `"Home"` | Plant name displayed on the HomeTouch screen. |
| `mdns` | `true` | Announces `_netcom._tcp.local.` on UDP `5353` for automatic discovery (requires `host_network: true` in HA). |
| `max_clients` | `8` | Max simultaneous WSS connections. |
| `tls_cert` / `tls_key` | `""` | Optional PEM certificate/key paths; if omitted, an in-memory self-signed certificate is generated automatically. |

### 7.2 How Each Device Type Works in `devices:` & `scenes:`

Devices in `hometouch:` fall into **three distinct architectural categories** depending on how they interact with the HomeTouch 3488:

1. **Actuators (Lights, Shutters) & Energy Meters/Central Units (`light`, `automation`, `energy`) — SCS `address` (`WHERE`) ONLY:**
   - The HomeTouch 3488 communicates with these devices **directly over the SCS bus** using their physical address.
   - They must therefore be configured **only** with `address` (`WHERE`) to appear in the topology map; they **cannot** be customized with `ha_entity`.
   - `device: "light"` → `type: "Light ON/OFF"` or `"Light Dimmer"`, `address: "11"` (e.g. `A+PL`).
   - `device: "automation"` → `type: "Shutter"`, `address: "21"`.
   - `device: "energy"` → `type: "Energy Meter"` or `"Energy Central Unit"`, `address: "52"` (`51..59`).

2. **Thermostats (`thermostat`) & Scenes (`scenes`) — Dual Support: SCS Bus (`address`/`own_cmd`) OR Home Assistant (`ha_entity`):**
   - These do not go directly from HomeTouch to the bus: HomeTouch 3488 requests them from the gateway.
   - **SCS Bus Mode:** if you configure only `address` (e.g., zone `1..99` for `thermostat`, or `address`/`own_cmd` for `scenes`), OpenOwnGateway translates and manages the physical SCS bus devices on behalf of HomeTouch.
   - **Home Assistant Mode:** if you set `ha_entity` (e.g., `climate.living_room` or `scene.goodnight`), OpenOwnGateway controls the corresponding Home Assistant entity instead of the SCS bus.
   - `device: "thermostat"` → `type: "ThermostatStandAlone"`, `address: "1"` (and optional `ha_entity`).
   - `scenes:` → `id`, `name`, `address`, optional `own_cmd` (e.g. `"*15*01*11##"`) or `ha_entity`.

3. **Media Players (`player`) & Alarm System (`alarm`) — Home Assistant Entities ONLY (No SCS Bus):**
   - These are also requested by HomeTouch 3488 from the gateway, but **they are NOT implemented as SCS bus devices**: they operate **exclusively through Home Assistant entities** (`ha_entity` and related fields).
   - `device: "player"` → `type: "Player"`, `address: "1"`, `ha_entity: "media_player.living_room"`.

### 7.3 Configuring the Alarm System (`hometouch.alarm`) in Detail

The `alarm:` section maps a Home Assistant alarm (`alarm_control_panel.*` + `binary_sensor.*`) onto the HomeTouch 3488 alarm screen:

- **`enabled` (`true`/`false`):** exposes the alarm control unit to HomeTouch 3488.
- **`pin` (string):** controls PIN verification when arming/disarming from the HomeTouch keypad (**HomeTouch 3488 requires a 6-digit PIN**, e.g. `"123456"`):
  - If `pin: ""` (empty), any PIN is accepted.
  - If set to a 6-digit code (e.g. `"123456"`), the gateway verifies the typed PIN before forwarding the command to HA.
  - You can specify **multiple valid 6-digit PINs** separated by space, comma `,`, or semicolon `;` (e.g. `"123456,654321"`).
- **`central_unit:` (Control unit binary status & faults):**
  *(Note: HomeTouch 3488 does not expose numeric sensors, only binary fault/OK indicators: `powerFault`, `batteryFault`, `gsmFault`)*:
  - `id`, `name`: identifier and display name on HomeTouch.
  - `ha_entity`: main `alarm_control_panel.*` entity in Home Assistant.
  - `power_entity`: `binary_sensor.*` mains power (`off` = mains fault `a_noPowerSupply`).
  - `battery_entity`: `binary_sensor.*` central unit battery fault (`on` = battery fault `d_lowBattery`).
  - `gsm_entity`: `binary_sensor.*` GSM module status (`off` = GSM fault `f_koGsm`).
- **`partitions:` (Alarm areas/zones):**
  - Each entry defines an independent partition shown on HomeTouch (`id`, `name`).
  - `ha_entity`: partition `alarm_control_panel.*` entity (`disarmed`, `arming`/`pending` → `delayed armed`, `armed*` → `armed`, `triggered` → `armed` + alarmed).
  - `alarm_entity`: optional `binary_sensor.*` indicating active alarm on that partition.
- **`sensors:` (Physical zones / contacts / detectors):**
  - Displays individual sensor status on HomeTouch and optionally allows bypassing them:
  - `id`, `name`: sensor ID and display name.
  - `ha_entity`: main `binary_sensor.*` (`on` = `"alarm"`, `off` = `"normal"`).
  - `problem_entity`: optional `binary_sensor.*` for tamper (`on` = `"tamper"`).
  - `battery_entity`: optional `binary_sensor.*` for low battery (`on` = triggers binary `d_lowBattery` fault on the central unit; 3488 only supports binary states).
  - `battery_level_entity`: optional `sensor.*` battery percentage in HA (if `< 20%`, converted into binary `d_lowBattery` for 3488, since 3488 does not display numeric percentages).
  - `bypass_entity`: optional `switch.*` or `input_boolean.*` to enable **sensor bypass** directly from the HomeTouch panel.

### 7.4 Complete `hometouch:` Example

```yaml
hometouch:
  enabled: true
  port: 8080
  installer_code: "123456"
  device_id: "000139c1"
  firmware_version: "3.87.13"
  plant_name: "My Home"
  mdns: true
  max_clients: 8

  floors:
    - id: "floor_0"
      name: "Ground Floor"
      number: 0
      rooms:
        - id: "room_living"
          name: "Living Room"
          devices:
            - id: "light_living"
              name: "Main Light"
              device: "light"
              type: "Light ON/OFF"
              address: "11"
            - id: "dimmer_sofa"
              name: "Sofa Dimmer"
              device: "light"
              type: "Light Dimmer"
              address: "12"
            - id: "shutter_living"
              name: "Window Shutter"
              device: "automation"
              type: "Shutter"
              address: "21"
            - id: "thermo_living"
              name: "Living Thermostat"
              device: "thermostat"
              type: "ThermostatStandAlone"
              address: "1"
              # ha_entity: "climate.living_room"   # Optional: use HA instead of SCS bus
            - id: "energy_main"
              name: "Main Meter"
              device: "energy"
              type: "Energy Meter"
              address: "52"
            - id: "player_living"
              name: "Living Speaker"
              device: "player"
              type: "Player"
              address: "1"
              ha_entity: "media_player.living_room"   # HA entity only

  scenes:
    - id: "1"
      name: "Leaving Home"
      address: "1"
      own_cmd: "*15*01*11##"
      # ha_entity: "scene.leaving_home"         # Optional: use HA scene instead of SCS bus

  alarm:
    enabled: true
    pin: "123456,654321"
    central_unit:
      id: "cu_1"
      name: "Home Alarm"
      ha_entity: "alarm_control_panel.home_alarm"
      power_entity: "binary_sensor.alarm_power"
      battery_entity: "binary_sensor.alarm_battery"
      gsm_entity: "binary_sensor.alarm_gsm"
    partitions:
      - id: "part_1"
        name: "Ground Floor"
        ha_entity: "alarm_control_panel.ground_floor"
        alarm_entity: "binary_sensor.ground_floor_alarm"
    sensors:
      - id: "sens_1"
        name: "Front Door"
        ha_entity: "binary_sensor.front_door"
        problem_entity: "binary_sensor.front_door_tamper"
        battery_entity: "binary_sensor.front_door_battery"
        battery_level_entity: "sensor.front_door_battery_level"
        bypass_entity: "switch.front_door_bypass"
```

---

## 8. Connecting OpenWebNet Clients (Home Assistant, OpenHAB, etc.)

In your OpenWebNet client (e.g., Home Assistant `myhome` / `openwebnet` integration):
- **Host:** IP of OpenOwnGateway (e.g. `192.168.1.207`, or `127.0.0.1` if running on the same HA host)
- **Port:** `20000` (matches `gateway.port`)
- **Password:** exact value of `gateway.password` (or `password_file`)
- **Gateway model:** select **Generic OpenWebNet Gateway** (if asked).

> **Note on the `WHEN` field:** The optional OpenWebNet `WHEN` field (`*WHO*WHAT*WHERE*WHEN##`) is **not implemented**.

---

## 9. Intercom / Videocitofonia (`vct:`), SQLite Archive & MQTT Discovery (`mqtt:`)

> **⚠️ Hardware Warning (`F422`):** The **SCS Automation** bus and the **SCS Video Door Entry (A/V)** bus must **never be directly wired or coupled together**. Always use a properly configured **BTicino `F422`** interface to bridge them.
>
> **⚠️ Privacy Notice & Disclaimer:** The 2-wire SCS bus is a shared broadcast medium: the Intercom interface (`WHO=6/8`) technically observes signaling for **all calls traversing the bus segment** it is connected to. The author **assumes no responsibility** for improper use, unauthorized monitoring, or privacy violations. Please **do not configure, log, or monitor internal units (`PI`) that do not belong to you** (especially in shared/multi-apartment buildings).

Added in **v1.0.4**, the optional `vct:` module tracks SCS `WHO=6/8` video door entry **signaling and actuators** (calls, intercom between internal units, lock openings, camera cycling, and standalone `WHO=6` relays — *no A/V media stream*).

### Why MQTT (Mosquitto Broker) Is Used
- Home Assistant's REST API (`/api/states/<entity_id>`) only creates **temporary** entities: they have no `unique_id`, cannot be assigned to an Area, disappear on HA restart until re-pushed, and cannot expose native action buttons.
- **MQTT Discovery** (via the official **Mosquitto broker** add-on) lets OpenOwnGateway **automatically register permanent entities** in Home Assistant's Entity Registry under the *OpenOwnGateway Intercom* device:
  - `sensor`: **Last Event** (human-readable string + JSON attributes),
  - `binary_sensor`: activity state for every configured unit (`PE`/`PI`),
  - `binary_sensor` + native **`button`** (*Open Lock* / *Trigger*): for every unit with `has_lock: true` or `kind: actuator`.
- *Note:* `WHO=1/2/4` lighting, shutters, and climate are intentionally **not** exported via MQTT Discovery, so you can continue using dedicated OpenWebNet integrations (e.g. `anotherjulien/MyHome`).

### 9.1 `mqtt:` Section
- `enabled` (`bool`, default `false`): enables the zero-dependency MQTT 3.1.1 client.
- `host` (`string`), `port` (`int`, default `1883`): broker address (on HA with Mosquitto add-on, use `core-mosquitto`).
- `username`, `password`: optional broker credentials.
- `client_id` (default `"openowngateway"`), `topic_prefix` (default `"openowngateway"`), `discovery_prefix` (default `"homeassistant"`).

### 9.2 `vct:` Section
- `enabled` (`bool`, default `false`): enables Intercom tracking, SQLite DB, and `/api/vct*`.
- `max_events` (`int`, `16..1000`, default `200`): default page size in the Web GUI **Intercom** tab.
- `retention_days` (`int`, default `5475` = 15 years, `0` = unlimited): automatic SQLite retention on startup.
- `db_path` (`string`, optional): SQLite database path (defaults to `<config_dir>/intercom_events.db`).
- `ha_last_event_entity` (`string`, optional): REST fallback/override entity for the last event string.
- `units[]`:
  - `address` (`0..4095`): 12-bit SCS address (`0..3999` internal `PI`, `4000..4095` external `PE`, or any standalone `WHO=6` actuator address).
  - `name`: display label.
  - `kind`: `"pe"` | `"pi"` | `"actuator"`.
  - `cmd_mode`: `"lock"` (`*6*10/*6*23`, default) | `"aux"` (`*6*12/*6*11`).
  - `has_lock` (`bool`): enables lock/trigger button for `pe`/`pi` units (always enabled for `actuator`).
  - `ha_entity`, `ha_lock_entity`: optional REST fallback/override entities.
