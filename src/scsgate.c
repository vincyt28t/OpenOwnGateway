#include "scsgate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

#define SCSGATE_RX_CAP 256
#define SCSGATE_RX_QUEUE_CAP 16

struct scsgate_handle {
#ifdef _WIN32
    HANDLE h;
#else
    int fd;
#endif
    char port_name[256];
    uint8_t rx_buf[SCSGATE_RX_CAP];
    size_t rx_len;
    bool poll_pending;
    scs_frame_t queued_rx[SCSGATE_RX_QUEUE_CAP];
    size_t q_head;
    size_t q_count;
    uint64_t dropped_rx_count;
};

static int serial_write_all(scsgate_t *dev, const uint8_t *buf, size_t len) {
#ifdef _WIN32
    if (dev->h == INVALID_HANDLE_VALUE) return -1;
    size_t sent = 0;
    while (sent < len) {
        DWORD w = 0;
        if (!WriteFile(dev->h, buf + sent, (DWORD)(len - sent), &w, NULL) || w == 0) {
            return -1;
        }
        sent += w;
    }
    return 0;
#else
    if (dev->fd < 0) return -1;
    size_t sent = 0;
    while (sent < len) {
        ssize_t w = write(dev->fd, buf + sent, len - sent);
        if (w < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                fd_set wfds;
                FD_ZERO(&wfds);
                FD_SET(dev->fd, &wfds);
                struct timeval tv;
                tv.tv_sec = 0;
                tv.tv_usec = 250000;
                int sel = select(dev->fd + 1, NULL, &wfds, NULL, &tv);
                if (sel > 0) continue;
                if (sel < 0 && errno == EINTR) continue;
                return -1;
            }
            return -1;
        }
        if (w == 0) return -1;
        sent += (size_t)w;
    }
    return 0;
#endif
}

/* Reads available bytes up to max_bytes within timeout_ms.
 * Returns >= 0 (bytes read; 0 on timeout), or -1 on EOF / fatal serial error. */
static int serial_read_some(scsgate_t *dev, uint8_t *dst, size_t max_bytes, int timeout_ms) {
#ifdef _WIN32
    if (dev->h == INVALID_HANDLE_VALUE) return -1;
    COMMTIMEOUTS to = {0};
    to.ReadIntervalTimeout = MAXDWORD;
    if (timeout_ms > 0) {
        to.ReadTotalTimeoutMultiplier = MAXDWORD;
        to.ReadTotalTimeoutConstant = (DWORD)timeout_ms;
    } else {
        to.ReadTotalTimeoutMultiplier = 0;
        to.ReadTotalTimeoutConstant = 0;
    }
    to.WriteTotalTimeoutConstant = 200;
    (void)SetCommTimeouts(dev->h, &to);
    DWORD r = 0;
    if (!ReadFile(dev->h, dst, (DWORD)max_bytes, &r, NULL)) {
        return -1;
    }
    return (int)r;
#else
    if (dev->fd < 0) return -1;
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(dev->fd, &rfds);
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    int sr = select(dev->fd + 1, &rfds, NULL, NULL, &tv);
    if (sr < 0) {
        return (errno == EINTR) ? 0 : -1;
    }
    if (sr == 0) {
        return 0; /* Timeout, no data yet */
    }
    ssize_t r = read(dev->fd, dst, max_bytes);
    if (r < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0;
        }
        return -1;
    }
    if (r == 0) {
        return -1; /* EOF / device disconnected */
    }
    return (int)r;
#endif
}

static bool serial_read_byte_timeout(scsgate_t *dev, uint8_t *out, int timeout_ms) {
    int got = serial_read_some(dev, out, 1, timeout_ms);
    return got == 1;
}

static bool serial_open_port(scsgate_t *dev) {
#ifdef _WIN32
    char full_name[280];
    snprintf(full_name, sizeof(full_name), "\\\\.\\%s", dev->port_name);
    dev->h = CreateFileA(full_name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (dev->h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(dev->h, &dcb)) {
        CloseHandle(dev->h);
        dev->h = INVALID_HANDLE_VALUE;
        return false;
    }
    dcb.BaudRate = CBR_115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;
    dcb.fDtrControl = DTR_CONTROL_DISABLE;
    if (!SetCommState(dev->h, &dcb)) {
        CloseHandle(dev->h);
        dev->h = INVALID_HANDLE_VALUE;
        return false;
    }
    (void)PurgeComm(dev->h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    return true;
#else
    dev->fd = open(dev->port_name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (dev->fd < 0) {
        return false;
    }
    struct termios tty;
    memset(&tty, 0, sizeof(tty));
    if (tcgetattr(dev->fd, &tty) != 0) {
        close(dev->fd);
        dev->fd = -1;
        return false;
    }
    tty.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON | IXOFF | IXANY);
    tty.c_oflag &= ~(tcflag_t)OPOST;
    tty.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    tty.c_cflag &= ~(tcflag_t)(CSIZE | PARENB | PARODD | CSTOPB);
#ifdef CRTSCTS
    tty.c_cflag &= ~(tcflag_t)CRTSCTS;
#endif
    tty.c_cflag |= (CS8 | CLOCAL | CREAD);
    if (cfsetispeed(&tty, B115200) != 0 || cfsetospeed(&tty, B115200) != 0) {
        close(dev->fd);
        dev->fd = -1;
        return false;
    }
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;
    if (tcsetattr(dev->fd, TCSANOW, &tty) != 0) {
        close(dev->fd);
        dev->fd = -1;
        return false;
    }
    (void)tcflush(dev->fd, TCIOFLUSH);
    return true;
#endif
}

static void serial_close_port(scsgate_t *dev) {
#ifdef _WIN32
    if (dev->h != INVALID_HANDLE_VALUE) {
        CloseHandle(dev->h);
        dev->h = INVALID_HANDLE_VALUE;
    }
#else
    if (dev->fd >= 0) {
        close(dev->fd);
        dev->fd = -1;
    }
#endif
    dev->rx_len = 0;
    dev->poll_pending = false;
}

scsgate_t *scsgate_open(const char *port_name) {
    if (!port_name || !*port_name || strlen(port_name) >= sizeof(((scsgate_t *)0)->port_name)) {
        return NULL;
    }
    scsgate_t *dev = calloc(1, sizeof(*dev));
    if (!dev) {
        return NULL;
    }
#ifdef _WIN32
    dev->h = INVALID_HANDLE_VALUE;
#else
    dev->fd = -1;
#endif
    snprintf(dev->port_name, sizeof(dev->port_name), "%s", port_name);
    if (!serial_open_port(dev)) {
        free(dev);
        return NULL;
    }
    return dev;
}

void scsgate_close(scsgate_t *dev) {
    if (!dev) return;
    serial_close_port(dev);
    free(dev);
}

static bool send_cmd_expect_k(scsgate_t *dev, const uint8_t *cmd, size_t len) {
    if (serial_write_all(dev, cmd, len) != 0) return false;
    for (int i = 0; i < 8; ++i) {
        uint8_t ack = 0;
        if (!serial_read_byte_timeout(dev, &ack, (i == 0) ? 250 : 40)) return false;
        if (ack == 'k') return true;
        if (ack == 'E') return false;
    }
    return false;
}

bool scsgate_init(scsgate_t *dev) {
    if (!dev) return false;
    dev->rx_len = 0;
    dev->poll_pending = false;
    const uint8_t no_eeprom[2] = {'@', 0x16};
    (void)serial_write_all(dev, no_eeprom, sizeof(no_eeprom));
    {
        uint8_t drain = 0;
        (void)serial_read_byte_timeout(dev, &drain, 100);
    }

    /* Use @MA (ASCII hex) + @F3 (dedup + drop 0xA5) + @Y3 (4-byte DES LOC CMD ARG) + @b */
    if (!send_cmd_expect_k(dev, (const uint8_t *)"@MA", 3)) return false;
    if (!send_cmd_expect_k(dev, (const uint8_t *)"@F3", 3)) return false;
    if (!send_cmd_expect_k(dev, (const uint8_t *)"@Y3", 3)) return false;
    if (!send_cmd_expect_k(dev, (const uint8_t *)"@b", 2)) return false;
    return true;
}

bool scsgate_reconnect(scsgate_t *dev) {
    if (!dev) return false;
    serial_close_port(dev);
    dev->rx_len = 0;
    dev->poll_pending = false;
    dev->q_head = 0;
    dev->q_count = 0;
    if (!serial_open_port(dev)) {
        return false;
    }
    return scsgate_init(dev);
}

static int hex_val(uint8_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return -1;
}

static void consume_rx(scsgate_t *dev, size_t count) {
    if (count >= dev->rx_len) {
        dev->rx_len = 0;
    } else {
        memmove(dev->rx_buf, dev->rx_buf + count, dev->rx_len - count);
        dev->rx_len -= count;
    }
}

static void queue_push_rx(scsgate_t *dev, const scs_frame_t *frame) {
    if (dev->q_count >= SCSGATE_RX_QUEUE_CAP) {
        /* Drop oldest only if internal queue is full */
        dev->q_head = (dev->q_head + 1) % SCSGATE_RX_QUEUE_CAP;
        dev->q_count--;
        dev->dropped_rx_count++;
        fprintf(stderr, "[scsgate] warning: rx queue full, dropped oldest frame (total=%llu)\n",
                (unsigned long long)dev->dropped_rx_count);
    }
    size_t tail = (dev->q_head + dev->q_count) % SCSGATE_RX_QUEUE_CAP;
    dev->queued_rx[tail] = *frame;
    dev->q_count++;
}

uint64_t scsgate_dropped_rx(const scsgate_t *dev) {
    return dev ? dev->dropped_rx_count : 0;
}

static bool queue_pop_rx(scsgate_t *dev, scs_frame_t *out) {
    if (dev->q_count == 0) return false;
    *out = dev->queued_rx[dev->q_head];
    dev->q_head = (dev->q_head + 1) % SCSGATE_RX_QUEUE_CAP;
    dev->q_count--;
    return true;
}

/* Read and parse one @r response step. Returns 1 if frame decoded into *out, 0 if none/partial, -1 on I/O error. */
static int poll_step_rx(scsgate_t *dev, scs_frame_t *out, int timeout_ms) {
    if (dev->rx_len < sizeof(dev->rx_buf)) {
        int r = serial_read_some(dev, dev->rx_buf + dev->rx_len,
                                 sizeof(dev->rx_buf) - dev->rx_len, timeout_ms);
        if (r < 0) {
            return -1;
        }
        dev->rx_len += (size_t)r;
    }

    if (dev->rx_len == 0) {
        return 0; /* Still waiting for @r reply; keep poll_pending=true */
    }

    if (dev->rx_buf[0] == '0') {
        consume_rx(dev, 1);
        dev->poll_pending = false;
        return 0;
    }

    int n = hex_val(dev->rx_buf[0]);
    if (n <= 0 || n > 8) {
        /* Resync on corrupt length byte instead of desynchronizing stream */
        consume_rx(dev, 1);
        dev->poll_pending = false;
        return 0;
    }

    size_t need = 1u + (size_t)n * 2u;
    if (dev->rx_len < need) {
        /* Partial frame arrived: preserve rx_buf and poll_pending for next tick */
        return 0;
    }

    uint8_t payload[8] = {0};
    for (int i = 0; i < n; ++i) {
        int hi = hex_val(dev->rx_buf[1 + i * 2]);
        int lo = hex_val(dev->rx_buf[1 + i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            consume_rx(dev, need);
            dev->poll_pending = false;
            return 0;
        }
        payload[i] = (uint8_t)((hi << 4) | lo);
    }

    consume_rx(dev, need);
    dev->poll_pending = false;

    if (n == 4) {
        scs_build_std(out, payload[0], payload[1], payload[2], payload[3]);
        return 1;
    }
    if (n == 8) {
        scs_build_ext(out, payload[0], payload[1], payload[2],
                      payload[3], payload[4], payload[5], payload[6], payload[7]);
        return 1;
    }
    return 0;
}

static bool drain_pending_poll(scsgate_t *dev) {
    /* Finish any in-flight @r transaction before issuing @W so we don't lose partial frames or misread ACK */
    for (int tries = 0; tries < 10 && dev->poll_pending; ++tries) {
        scs_frame_t tmp;
        int rc = poll_step_rx(dev, &tmp, 25);
        if (rc < 0) return false;
        if (rc == 1) {
            queue_push_rx(dev, &tmp);
            return true;
        }
    }
    if (dev->poll_pending) {
        /* Timed out waiting for stale @r reply; reset partial state */
        dev->rx_len = 0;
        dev->poll_pending = false;
    }
    return true;
}

bool scsgate_send_frame(scsgate_t *dev, const scs_frame_t *frame) {
    if (!dev || !frame) return false;
    if (dev->poll_pending) {
        if (!drain_pending_poll(dev)) return false;
    }

    char pkt[32];
    int n = 0;
    if (frame->len == SCS_STD_LEN) {
        n = snprintf(pkt, sizeof(pkt), "@W4%02X%02X%02X%02X",
                     frame->bytes[1], frame->bytes[2], frame->bytes[3], frame->bytes[4]);
        if (n != 11) return false;
    } else if (frame->len == SCS_EXT_LEN) {
        n = snprintf(pkt, sizeof(pkt), "@W8%02X%02X%02X%02X%02X%02X%02X%02X",
                     frame->bytes[1], frame->bytes[2], frame->bytes[3], frame->bytes[4],
                     frame->bytes[5], frame->bytes[6], frame->bytes[7], frame->bytes[8]);
        if (n != 19) return false;
    } else {
        return false;
    }
    return send_cmd_expect_k(dev, (const uint8_t *)pkt, (size_t)n);
}

int scsgate_poll_frame(scsgate_t *dev, scs_frame_t *out) {
    if (!dev || !out) return -1;

    if (queue_pop_rx(dev, out)) {
        return 1;
    }

    if (!dev->poll_pending) {
        if (serial_write_all(dev, (const uint8_t *)"@r", 2) != 0) {
            return -1;
        }
        dev->poll_pending = true;
    }

    return poll_step_rx(dev, out, 15);
}
