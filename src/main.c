#include "own_server.h"
#include "gateway_config.h"
#include "hometouch_server.h"
#include "mqtt_client.h"
#include "vct_service.h"
#include "web_gui.h"
#include "win_launcher.h"
#include "scsgate.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

typedef struct {
    const char *bind_ip;
    uint16_t port;
    const char *password;
    scsgate_t *dev;
} win_own_args_t;

static DWORD WINAPI win_own_thread(LPVOID arg) {
    win_own_args_t *a = (win_own_args_t *)arg;
    own_server_run(a->bind_ip, a->port, a->password, a->dev);
    return 0;
}

static void win_on_stop_cb(void) {
    web_gui_stop();
    hometouch_server_stop();
}
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parse_port_strict(const char *s, uint16_t *out) {
    if (!s || !*s) return false;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (*end != '\0' || v < 1 || v > 65535) return false;
    *out = (uint16_t)v;
    return true;
}

static bool is_valid_open_password(const char *pwd) {
    if (!pwd) return false;
    size_t len = strlen(pwd);
    if (len == 0 || len > 30) return false;
    for (size_t i = 0; i < len; ++i) {
        if (!isalnum((unsigned char)pwd[i])) {
            return false;
        }
    }
    return true;
}

static bool is_loopback_ip(const char *ip) {
    return ip && (strcmp(ip, "127.0.0.1") == 0 || strncmp(ip, "127.", 4) == 0);
}

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static bool read_password_file(const char *path, char *out, size_t cap) {
#ifndef _WIN32
    int fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) != 0) {
        close(fd);
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        fprintf(stderr, "Security error: password file %s must be a regular file\n", path);
        close(fd);
        return false;
    }
    if (st.st_uid != getuid() && st.st_uid != 0) {
        fprintf(stderr, "Security error: password file %s must be owned by current user or root\n", path);
        close(fd);
        return false;
    }
    if ((st.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
        fprintf(stderr, "Security error: password file %s must not be accessible by group/others (use chmod 600)\n", path);
        close(fd);
        return false;
    }
    FILE *fp = fdopen(fd, "rb");
    if (!fp) {
        close(fd);
        return false;
    }
#else
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
#endif
    size_t n = fread(out, 1, cap - 1, fp);
    if (ferror(fp)) {
        fclose(fp);
        return false;
    }
    bool at_eof = (feof(fp) != 0);
    if (!at_eof) {
        int extra = fgetc(fp);
        if (ferror(fp) || extra != EOF) {
            fclose(fp);
            return false;
        }
    }
    fclose(fp);
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) {
        out[--n] = '\0';
    }
    if (memchr(out, '\0', n) != NULL) {
        fprintf(stderr, "Security error: password file %s contains NUL byte\n", path);
        return false;
    }
    return is_valid_open_password(out);
}

static void print_usage(const char *prog) {
    printf("Usage: %s [-c <config.yaml>] [-b <bind_ip>] [-p <port>] [-P <pwd> | -F <pwd_file>] [-d <serial_device> | --dry-run] [-v]\n", prog);
    printf("  -c <config.yaml>    Load YAML configuration (gateway + HomeTouch 3488)\n");
    printf("  -b <bind_ip>        Bind IPv4 address (default: 127.0.0.1)\n");
    printf("  -p <port>           TCP port 1..65535 (default: 20000)\n");
    printf("  -P <open_password>  Alphanumeric password (max 30 chars) for F461 *98*2## auth\n");
    printf("  -F <password_file>  Read OpenWebNet password from file (recommended over -P)\n");
    printf("  -d <serial_device>  SCSGate port (e.g. COM3 or /dev/ttyUSB0)\n");
    printf("  --dry-run           Run without hardware, print SCS frames\n");
    printf("  -v                  Verbose logging of OWN and SCS frames\n");
}

int main(int argc, char **argv) {
    gateway_config_t cfg;
    gateway_config_init_defaults(&cfg);

    bool gui_mode = false;
    win_launcher_opts_t gui_opts = {false};
#ifdef _WIN32
    if (argc == 1) {
        char gui_cfg_path[260] = {0};
        if (!win_launcher_show_dialog(&cfg, gui_cfg_path, sizeof(gui_cfg_path), &gui_opts)) {
            return 0;
        }
        gui_mode = true;
    } else if (GetStdHandle(STD_OUTPUT_HANDLE) == NULL) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE *f_out = NULL, *f_err = NULL;
            freopen_s(&f_out, "CONOUT$", "w", stdout);
            freopen_s(&f_err, "CONOUT$", "w", stderr);
        }
    }
#endif

    const char *config_path = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            config_path = argv[++i];
        }
    }
    if (config_path) {
        char err_buf[256] = {0};
        if (!gateway_config_load_yaml(&cfg, config_path, err_buf, sizeof(err_buf))) {
            fprintf(stderr, "Config error: %s\n", err_buf[0] ? err_buf : config_path);
            return 1;
        }
    }

    const char *bind_ip = cfg.bind_ip;
    uint16_t port = cfg.port;
    const char *password = cfg.password[0] ? cfg.password : NULL;
    char pwd_buf[64];
    const char *serial_dev = cfg.serial_device[0] ? cfg.serial_device : NULL;
    bool dry_run = cfg.dry_run;
    bool verbose = cfg.verbose;

    memset(pwd_buf, 0, sizeof(pwd_buf));
    if (!password && cfg.password_file[0]) {
        if (!read_password_file(cfg.password_file, pwd_buf, sizeof(pwd_buf))) {
            fprintf(stderr, "Failed to read valid password (1..30 alnum chars) from %s\n", cfg.password_file);
            return 1;
        }
        password = pwd_buf;
    }

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            ++i;
        } else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
            bind_ip = argv[++i];
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            if (!parse_port_strict(argv[++i], &port)) {
                fprintf(stderr, "Invalid TCP port (must be 1..65535)\n");
                return 1;
            }
        } else if (strcmp(argv[i], "-P") == 0 && i + 1 < argc) {
            password = argv[++i];
            if (!is_valid_open_password(password)) {
                fprintf(stderr, "Invalid password: must be 1..30 alphanumeric characters\n");
                return 1;
            }
        } else if (strcmp(argv[i], "-F") == 0 && i + 1 < argc) {
            if (!read_password_file(argv[++i], pwd_buf, sizeof(pwd_buf))) {
                fprintf(stderr, "Failed to read valid password (1..30 alnum chars) from file\n");
                return 1;
            }
            password = pwd_buf;
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            serial_dev = argv[++i];
        } else if (strcmp(argv[i], "--dry-run") == 0) {
            dry_run = true;
        } else if (strcmp(argv[i], "-v") == 0) {
            verbose = true;
        } else {
            print_usage(argv[0]);
            return 1;
        }
    }

    if (!is_loopback_ip(bind_ip) && (!password || password[0] == '\0')) {
        fprintf(stderr, "Security error: binding to non-loopback IP (%s) requires -P or -F password\n", bind_ip);
        if (gui_mode) win_launcher_error_box("Security Error", "Binding to a non-loopback IP requires an OWN password in config.yaml.");
        return 1;
    }

    scsgate_t *dev = NULL;
    if (!dry_run) {
        if (!serial_dev) {
            fprintf(stderr, "Specify -d <serial_device> or --dry-run\n");
            if (gui_mode) win_launcher_error_box("Serial Error", "Specify a valid COM port or enable Dry-Run.");
            return 1;
        }
        dev = scsgate_open(serial_dev);
        if (!dev || !scsgate_init(dev)) {
            fprintf(stderr, "Failed to initialize SCSGate on %s\n", serial_dev);
            if (gui_mode) {
                char msg[512];
                snprintf(msg, sizeof(msg), "Unable to initialize SCSGate on %s.\nVerify that the adapter is connected or enable Dry-Run.", serial_dev);
                win_launcher_error_box("SCSGate Error", msg);
            }
            scsgate_close(dev);
            return 1;
        }
    }

    if (cfg.ht.enabled && hometouch_server_start(&cfg, bind_ip, verbose) != 0) {
        if (gui_mode) win_launcher_error_box("HomeTouch Error", "Unable to start HomeTouch HTTPS/WSS server.");
        scsgate_close(dev);
        return 1;
    }

    if (cfg.web_gui.enabled && web_gui_start(&cfg, bind_ip) != 0) {
        if (gui_mode) win_launcher_error_box("Web GUI Error", "Unable to start Web GUI on the configured port.");
        hometouch_server_stop();
        scsgate_close(dev);
        return 1;
    }

    vct_service_init(&cfg);
    vct_service_set_change_cb(web_gui_notify_vct);
    vct_service_set_ha_rest_cb(hometouch_ha_push_state);
    if (cfg.mqtt.enabled) {
        mqtt_client_start(&cfg, vct_service_publish_mqtt_discovery, vct_service_on_mqtt_message);
    }

    own_server_set_verbose(verbose);
    own_server_set_max_clients(cfg.max_clients);
    {
        char ulog[300] = {0};
        if (cfg.unknown_log_path[0]) {
            snprintf(ulog, sizeof(ulog), "%s", cfg.unknown_log_path);
        } else if (cfg.config_path[0]) {
            snprintf(ulog, sizeof(ulog), "%s", cfg.config_path);
            char *sl = strrchr(ulog, '/');
            char *bs = strrchr(ulog, '\\');
            char *sep = (sl && bs) ? (sl > bs ? sl : bs) : (sl ? sl : bs);
            if (sep && (size_t)(ulog + sizeof(ulog) - (sep + 1)) >= sizeof("unknown_frames.log")) {
                snprintf(sep + 1, (size_t)(ulog + sizeof(ulog) - (sep + 1)), "unknown_frames.log");
            } else {
                snprintf(ulog, sizeof(ulog), "unknown_frames.log");
            }
        } else {
            snprintf(ulog, sizeof(ulog), "unknown_frames.log");
        }
        own_server_set_unknown_log(cfg.unknown_log, ulog);
        own_server_set_ref_gateway(cfg.ref_gateway_enabled, cfg.ref_gateway_host,
                                   cfg.ref_gateway_port, cfg.ref_gateway_password);
        {
            char dlog[300] = {0}, dhlog[300] = {0};
            const char *base_dir = cfg.config_path;
            for (int which = 0; which < 2; ++which) {
                char *dst = (which == 0) ? dlog : dhlog;
                const char *custom = (which == 0) ? cfg.deep_log_path : cfg.deep_log_ht_path;
                const char *fname = (which == 0) ? "deep_frames.log" : "deep_hometouch.log";
                size_t flen = strlen(fname) + 1;
                if (custom[0]) {
                    snprintf(dst, 300, "%s", custom);
                } else if (base_dir[0]) {
                    snprintf(dst, 300, "%s", base_dir);
                    char *sl = strrchr(dst, '/');
                    char *bs = strrchr(dst, '\\');
                    char *sep = (sl && bs) ? (sl > bs ? sl : bs) : (sl ? sl : bs);
                    if (sep && (size_t)(dst + 300 - (sep + 1)) >= flen) {
                        snprintf(sep + 1, (size_t)(dst + 300 - (sep + 1)), "%s", fname);
                    } else {
                        snprintf(dst, 300, "%s", fname);
                    }
                } else {
                    snprintf(dst, 300, "%s", fname);
                }
            }
            own_server_set_deep_log(cfg.deep_log_enabled, dlog, dhlog,
                                    cfg.deep_log_whos, cfg.deep_log_exclude_whos,
                                    cfg.deep_log_include_btgw, cfg.deep_log_include_ht);
        }
    }
#ifdef _WIN32
    if (gui_mode) {
        if (gui_opts.open_browser && cfg.web_gui.enabled) {
            const char *host = (strcmp(bind_ip, "0.0.0.0") == 0) ? "127.0.0.1" : bind_ip;
            char url[128];
            snprintf(url, sizeof(url), "http://%s:%u/", host, (unsigned)cfg.web_gui.port);
            ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
        }
        win_own_args_t args = { bind_ip, port, password, dev };
        HANDLE th = CreateThread(NULL, 0, win_own_thread, &args, 0, NULL);
        win_launcher_show_running_window(cfg.web_gui.port, bind_ip, cfg.web_gui.enabled, win_on_stop_cb);
        if (th) CloseHandle(th);
        scsgate_close(dev);
        return 0;
    }
#else
    (void)gui_mode;
    (void)gui_opts;
#endif
    int rc = own_server_run(bind_ip, port, password, dev);
    mqtt_client_stop();
    vct_service_shutdown();
    web_gui_stop();
    hometouch_server_stop();
    scsgate_close(dev);
    return rc;
}
