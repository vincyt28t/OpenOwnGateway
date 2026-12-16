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
