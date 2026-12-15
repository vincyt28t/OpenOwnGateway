#ifndef WIN_LAUNCHER_H
#define WIN_LAUNCHER_H

#include "gateway_config.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool open_browser;
} win_launcher_opts_t;

/* Shows a native Windows configuration/launch dialog when the .exe is started
 * without CLI arguments. Returns true if the user clicked "Avvia Gateway",
 * false if cancelled.
 */
bool win_launcher_show_dialog(gateway_config_t *cfg, char *config_path_out,
                              size_t config_path_cap, win_launcher_opts_t *opts);

/* Opens a compact Windows control window while the gateway runs in the background,
 * offering "Apri Web GUI" and "Arresta Gateway" buttons.
 */
void win_launcher_show_running_window(uint16_t web_port, const char *bind_ip,
                                      bool web_enabled, void (*on_stop)(void));

/* Shows a native Windows error dialog. */
void win_launcher_error_box(const char *title, const char *msg);

#ifdef __cplusplus
}
#endif

#endif /* WIN_LAUNCHER_H */
