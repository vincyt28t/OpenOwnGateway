CC ?= gcc
MINGW_CC ?= x86_64-w64-mingw32-gcc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror -pedantic -D_POSIX_C_SOURCE=200809L -Iinclude -Isrc -Ithird_party
LDFLAGS ?= -lssl -lcrypto -lsqlite3 -lm -pthread

TR_SRCS = src/scs_translator.c \
	src/translators/who0_1_2.c \
	src/translators/who3_4_5.c \
	src/translators/who6_16.c \
	src/translators/who9_13_15.c \
	src/translators/who18_22_25.c \
	src/translators/who10xx.c \
	src/translators/scs_rx.c

SRCS = src/own_protocol.c src/own_hmac.c $(TR_SRCS) src/scsgate.c src/own_server.c src/gateway_config.c src/vct_db.c src/mqtt_client.c src/vct_service.c src/hometouch_server.c src/web_gui.c src/win_launcher.c third_party/cJSON.c src/main.c
TEST_SRCS = src/own_protocol.c src/own_hmac.c $(TR_SRCS) tests/test_gateway.c

.PHONY: all test asan windows clean

all: openowngateway

openowngateway: $(SRCS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDFLAGS)

test: test_gateway test_roundtrip_stress all
	./test_gateway
	./test_roundtrip_stress
	python3 tests/test_tcp_hmac.py
	python3 tests/test_pty_scsgate.py
	python3 tests/test_hometouch_wss.py

test_gateway: $(TEST_SRCS)
	$(CC) $(CFLAGS) -o $@ $(TEST_SRCS)

test_roundtrip_stress: $(TR_SRCS) src/own_protocol.c src/own_hmac.c tests/test_roundtrip_stress.c
	$(CC) $(CFLAGS) -o $@ src/own_protocol.c src/own_hmac.c $(TR_SRCS) tests/test_roundtrip_stress.c

asan:
	$(CC) $(CFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer -o test_gateway_asan $(TEST_SRCS)
	./test_gateway_asan
	rm -f test_gateway_asan

windows:
	$(MINGW_CC) $(CFLAGS) -D__USE_MINGW_ANSI_STDIO=1 -mwindows -static -o OpenOwnGateway.exe $(SRCS) -lssl -lcrypto -lsqlite3 -lws2_32 -lcrypt32 -lbcrypt -lgdi32 -lcomdlg32 -lshell32 -ladvapi32

clean:
	rm -rf openowngateway OpenOwnGateway.exe own_scsgate_gateway own_scsgate_gateway.exe test_gateway test_gateway.exe test_roundtrip_stress test_roundtrip_stress.exe test_gateway_asan tests/__pycache__
