#ifndef WEB_GUI_H
#define WEB_GUI_H

#include "gateway_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the embedded HTTP + WebSocket Web GUI server on cfg->web_gui.port.
 * Returns 0 on success, non-zero on error.
 */
int web_gui_start(gateway_config_t *cfg, const char *bind_ip);

/* Stops the Web GUI server and joins its background thread. */
void web_gui_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* WEB_GUI_H */
