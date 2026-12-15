#ifndef SCSGATE_H
#define SCSGATE_H

#include "scs_translator.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct scsgate_handle scsgate_t;

/* Opens serial port (e.g. "COM3" on Windows, "/dev/ttyUSB0" on Linux) at 115200 8N1. */
scsgate_t *scsgate_open(const char *port_name);

/* Closes serial port and frees handle. */
void scsgate_close(scsgate_t *dev);

/* Sends @\x16, @MA, @F3, @Y3, @b init sequence (ASCII hex, dedup + drop 0xA5, 4-byte mode). */
bool scsgate_init(scsgate_t *dev);

/* Sends a 7-byte or 11-byte SCS wire frame using @W<len><bytes>. */
bool scsgate_send_frame(scsgate_t *dev, const scs_frame_t *frame);

/* Polls next buffered frame via @r (non-blocking state machine preserving partial frames).
 * Returns 1 if frame read, 0 if empty/pending, -1 on serial error/disconnect. */
int scsgate_poll_frame(scsgate_t *dev, scs_frame_t *out);

/* Attempts to reopen and re-initialize the serial port after a disconnect or error. */
bool scsgate_reconnect(scsgate_t *dev);

/* Returns number of RX frames dropped due to internal queue overflow. */
uint64_t scsgate_dropped_rx(const scsgate_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* SCSGATE_H */
