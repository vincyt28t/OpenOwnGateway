#!/bin/sh
set -e

OPTS="/data/options.json"
CFG_FILE="/homeassistant/openowngateway/config.yaml"
SERIAL_DEV="/dev/ttyUSB0"
DRY_RUN="false"
VERBOSE="false"

if [ -f "$OPTS" ]; then
    VAL=$(jq -r '.config_file // empty' "$OPTS")
    [ -n "$VAL" ] && CFG_FILE="$VAL"
    VAL=$(jq -r '.serial_device // empty' "$OPTS")
    [ -n "$VAL" ] && SERIAL_DEV="$VAL"
    DRY_RUN=$(jq -r '.dry_run // false' "$OPTS")
    VERBOSE=$(jq -r '.verbose // false' "$OPTS")
fi

CFG_DIR=$(dirname "$CFG_FILE")
mkdir -p "$CFG_DIR"

if [ ! -f "$CFG_FILE" ]; then
    echo "[addon] Creating initial config at $CFG_FILE"
    cat > "$CFG_FILE" <<EOF
gateway:
  bind: "0.0.0.0"
  port: 20000
  password: "changeme123"
  serial_device: "${SERIAL_DEV}"
  dry_run: ${DRY_RUN}
  verbose: ${VERBOSE}

web_gui:
  enabled: true
  port: 8088

hometouch:
  enabled: true
  port: 8080
  device_id: "000139c1"
  firmware_version: "3.87.13"
  plant_name: "Home"
  mdns: true
EOF
fi

ARGS="-c ${CFG_FILE}"
[ "$DRY_RUN" = "true" ] && ARGS="${ARGS} --dry-run"
[ "$VERBOSE" = "true" ] && ARGS="${ARGS} -v"
if [ "$DRY_RUN" != "true" ] && [ -n "$SERIAL_DEV" ]; then
    ARGS="${ARGS} -d ${SERIAL_DEV}"
fi

echo "[addon] Starting openowngateway ${ARGS}"
exec /usr/local/bin/openowngateway ${ARGS}
