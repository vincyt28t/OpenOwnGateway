# OpenOwnGateway — Home Assistant Add-on

Add-on ufficiale del repository **OpenOwnGateway** per eseguire il gateway OpenWebNet ↔ SCSGate, il bridge HomeTouch 3488 e la Web GUI Studio direttamente dentro Home Assistant OS / Supervised.

> **Stato sperimentale:** Questo add-on è nelle fasi iniziali di sviluppo. Alcuni `WHO` e dispositivi SCS fisici non sono ancora stati testati su hardware reale: se riscontri anomalie, attiva `verbose: true` nelle opzioni e apri una Issue su GitHub allegando i log.

## Installazione in Home Assistant

1. Vai in **Impostazioni → Componenti aggiuntivi → Raccolta componenti aggiuntivi**.
2. Clicca sul menu in alto a destra (**⋮**) → **Repository**.
3. Aggiungi l'URL del repository GitHub:
   `https://github.com/vincyt28t/OpenOwnGateway`
4. Cerca **OpenOwnGateway**, installalo e imposta la porta seriale del tuo modulo SCSGate (es. `/dev/ttyUSB0`).
5. Al primo avvio verrà creato automaticamente `openowngateway/config.yaml` nella cartella `/config` di Home Assistant (vista dall'add-on come `/homeassistant/openowngateway/config.yaml`), che potrai personalizzare secondo necessità.
