ARG BUILD_FROM=debian:bookworm-slim
FROM ${BUILD_FROM} AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    gcc libc6-dev make libssl-dev libsqlite3-dev && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /build
COPY Makefile ./
COPY include/ ./include/
COPY src/ ./src/
COPY third_party/ ./third_party/

RUN make openowngateway

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
    libssl3 libsqlite3-0 jq ca-certificates && \
    rm -rf /var/lib/apt/lists/*

COPY --from=builder /build/openowngateway /usr/local/bin/openowngateway
COPY ha_addon/run.sh /run.sh
RUN sed -i 's/\r$//' /run.sh && chmod +x /run.sh

LABEL org.opencontainers.image.title="OpenOwnGateway" \
      org.opencontainers.image.description="Clean-room OpenWebNet <-> SCSGate gateway, HomeTouch 3488 bridge & Web GUI Studio" \
      org.opencontainers.image.source="https://github.com/vincyt28t/OpenOwnGateway"

CMD ["/run.sh"]
