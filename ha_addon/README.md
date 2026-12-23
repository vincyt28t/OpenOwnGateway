# OpenOwnGateway — Home Assistant Add-on

Official **OpenOwnGateway** repository add-on to run the OpenWebNet ↔ SCSGate gateway, the HomeTouch 3488 bridge, and Web GUI Studio directly inside Home Assistant OS / Supervised.

> **Experimental Status:** This add-on is in early development. Some `WHO` categories and physical SCS devices have not yet been tested on real hardware: if you encounter issues, enable `verbose: true` in the options and open a GitHub Issue with the logs.

## Installation in Home Assistant

1. Go to **Settings → Add-ons → Add-on Store**.
2. Click the top-right menu (**⋮**) → **Repositories**.
3. Add the GitHub repository URL:
   `https://github.com/vincyt28t/OpenOwnGateway`
4. Search for **OpenOwnGateway**, install it, and configure your SCSGate serial port (e.g., `/dev/ttyUSB0`).
5. On first startup, `openowngateway/config.yaml` will be automatically created in Home Assistant's `/config` directory (seen by the add-on as `/homeassistant/openowngateway/config.yaml`), which you can customize as needed.

## Intercom (`WHO=6/8`), SQLite Archive & MQTT Discovery (v1.0.4)

> **Hardware Warning (`F422`):** Never directly wire/couple the **SCS Automation** bus and the **SCS Video Door Entry (A/V)** bus together. Always use a properly configured **BTicino `F422`** interface to bridge them.
>
> **Privacy & Disclaimer:** On shared 2-wire SCS buses, the Intercom interface sees all `WHO=6/8` call signaling on that segment. The author assumes no responsibility for improper use or unauthorized monitoring; **do not configure or log internal units (`PI`) that do not belong to you.**

- Enable **`vct:`** (via `config.yaml` or **Web GUI → Full Configuration → Intercom**) to track calls, intercom sessions, lock openings, camera switching, and standalone `WHO=6` actuators (`kind: actuator`, `cmd_mode: lock` `10/23` or `aux` `12/11`).
- Events are persisted in a WAL-mode **SQLite** database (`/homeassistant/openowngateway/intercom_events.db`, default `5475`-day / 15-year retention) with live WebSocket refresh, filters, and pagination in the **Intercom** tab.
- Enable **`mqtt:`** (e.g. host `core-mosquitto`, port `1883` with the official **Mosquitto broker** add-on) to automatically register persistent Home Assistant entities with `unique_id` (`Last Event` sensor, per-unit activity `binary_sensor`, lock/actuator `binary_sensor`, and native *Open Lock* / *Trigger* buttons).
