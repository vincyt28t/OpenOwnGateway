#include "win_launcher.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IDC_CFG_PATH    101
#define IDC_BTN_BROWSE  102
#define IDC_COMBO_COM   103
#define IDC_BIND_IP     104
#define IDC_PORT_OWN    105
#define IDC_PORT_WEB    106
#define IDC_CHK_DRYRUN  107
#define IDC_CHK_VERBOSE 108
#define IDC_CHK_BROWSER 109
#define IDC_BTN_START   110
#define IDC_BTN_CANCEL  111

#define IDC_RUN_OPEN    201
#define IDC_RUN_STOP    202

typedef struct {
    gateway_config_t *cfg;
    char *cfg_path;
    size_t cfg_path_cap;
    win_launcher_opts_t *opts;
    HWND hwnd;
    HWND ed_cfg, cb_com, ed_bind, ed_own, ed_web;
    HWND chk_dry, chk_verb, chk_browser;
    bool done;
    bool accepted;
} launcher_state_t;

static void safe_copy_w(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void populate_com_ports(HWND cb, const char *current) {
    SendMessageA(cb, CB_RESETCONTENT, 0, 0);
    HKEY hKey = NULL;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        char val_name[256];
        char data[64];
        for (DWORD idx = 0; ; ++idx) {
            DWORD vn_len = sizeof(val_name);
            DWORD dt_len = sizeof(data);
            DWORD type = 0;
            LONG rc = RegEnumValueA(hKey, idx, val_name, &vn_len, NULL, &type, (LPBYTE)data, &dt_len);
            if (rc != ERROR_SUCCESS) break;
            if (type == REG_SZ && data[0] != '\0') {
                SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)data);
            }
        }
        RegCloseKey(hKey);
    }
    if (current && current[0]) {
        if (SendMessageA(cb, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)current) == CB_ERR) {
            SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)current);
        }
        SetWindowTextA(cb, current);
    } else if (SendMessageA(cb, CB_GETCOUNT, 0, 0) > 0) {
        SendMessageA(cb, CB_SETCURSEL, 0, 0);
    }
}

static void apply_cfg_to_controls(launcher_state_t *st) {
    char buf[32];
    SetWindowTextA(st->ed_cfg, st->cfg_path);
    populate_com_ports(st->cb_com, st->cfg->serial_device);
    SetWindowTextA(st->ed_bind, st->cfg->bind_ip[0] ? st->cfg->bind_ip : "0.0.0.0");
    snprintf(buf, sizeof(buf), "%u", (unsigned)st->cfg->port);
    SetWindowTextA(st->ed_own, buf);
    snprintf(buf, sizeof(buf), "%u", (unsigned)(st->cfg->web_gui.port ? st->cfg->web_gui.port : 8088));
    SetWindowTextA(st->ed_web, buf);
    SendMessageA(st->chk_dry, BM_SETCHECK, st->cfg->dry_run ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageA(st->chk_verb, BM_SETCHECK, st->cfg->verbose ? BST_CHECKED : BST_UNCHECKED, 0);
}

static void set_ui_font(HWND h) {
    SendMessageA(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
}

static LRESULT CALLBACK launcher_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    launcher_state_t *st = (launcher_state_t *)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA *)lp;
            st = (launcher_state_t *)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            st->hwnd = hwnd;

            HWND lbl1 = CreateWindowExA(0, "STATIC", "File config.yaml:", WS_CHILD | WS_VISIBLE,
                16, 16, 120, 20, hwnd, NULL, NULL, NULL);
            st->ed_cfg = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                16, 38, 320, 24, hwnd, (HMENU)IDC_CFG_PATH, NULL, NULL);
            HWND btn_br = CreateWindowExA(0, "BUTTON", "Sfoglia...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                344, 37, 86, 26, hwnd, (HMENU)IDC_BTN_BROWSE, NULL, NULL);

            HWND lbl2 = CreateWindowExA(0, "STATIC", "Porta Seriale SCSGate (COM):", WS_CHILD | WS_VISIBLE,
                16, 74, 200, 20, hwnd, NULL, NULL, NULL);
            st->cb_com = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWN | WS_VSCROLL,
                16, 96, 200, 140, hwnd, (HMENU)IDC_COMBO_COM, NULL, NULL);

            HWND lbl3 = CreateWindowExA(0, "STATIC", "Bind IP:", WS_CHILD | WS_VISIBLE,
                230, 74, 200, 20, hwnd, NULL, NULL, NULL);
            st->ed_bind = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                230, 96, 200, 24, hwnd, (HMENU)IDC_BIND_IP, NULL, NULL);

            HWND lbl4 = CreateWindowExA(0, "STATIC", "Porta OWN:", WS_CHILD | WS_VISIBLE,
                16, 134, 95, 20, hwnd, NULL, NULL, NULL);
            st->ed_own = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_NUMBER,
                16, 156, 95, 24, hwnd, (HMENU)IDC_PORT_OWN, NULL, NULL);

            HWND lbl5 = CreateWindowExA(0, "STATIC", "Porta Web GUI:", WS_CHILD | WS_VISIBLE,
                125, 134, 110, 20, hwnd, NULL, NULL, NULL);
            st->ed_web = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_NUMBER,
                125, 156, 95, 24, hwnd, (HMENU)IDC_PORT_WEB, NULL, NULL);

            st->chk_dry = CreateWindowExA(0, "BUTTON", "Dry-Run (senza hardware SCSGate)",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 16, 194, 300, 22, hwnd, (HMENU)IDC_CHK_DRYRUN, NULL, NULL);
            st->chk_verb = CreateWindowExA(0, "BUTTON", "Verbose (log dettagliato OWN/SCS)",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 16, 220, 300, 22, hwnd, (HMENU)IDC_CHK_VERBOSE, NULL, NULL);
            st->chk_browser = CreateWindowExA(0, "BUTTON", "Apri Web GUI nel browser all'avvio",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 16, 246, 300, 22, hwnd, (HMENU)IDC_CHK_BROWSER, NULL, NULL);
            SendMessageA(st->chk_browser, BM_SETCHECK, BST_CHECKED, 0);

            HWND btn_ok = CreateWindowExA(0, "BUTTON", "Avvia Gateway", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                220, 286, 120, 30, hwnd, (HMENU)IDC_BTN_START, NULL, NULL);
            HWND btn_no = CreateWindowExA(0, "BUTTON", "Annulla", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                348, 286, 82, 30, hwnd, (HMENU)IDC_BTN_CANCEL, NULL, NULL);

            HWND ctrls[] = {lbl1, st->ed_cfg, btn_br, lbl2, st->cb_com, lbl3, st->ed_bind,
                            lbl4, st->ed_own, lbl5, st->ed_web, st->chk_dry, st->chk_verb,
                            st->chk_browser, btn_ok, btn_no};
            for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); ++i) set_ui_font(ctrls[i]);

            apply_cfg_to_controls(st);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == IDC_BTN_BROWSE && st) {
                char file_buf[260] = {0};
                GetWindowTextA(st->ed_cfg, file_buf, sizeof(file_buf));
                OPENFILENAMEA ofn;
                memset(&ofn, 0, sizeof(ofn));
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFilter = "YAML Config (*.yaml;*.yml)\0*.yaml;*.yml\0All Files (*.*)\0*.*\0";
                ofn.lpstrFile = file_buf;
                ofn.nMaxFile = sizeof(file_buf);
                ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
                if (GetOpenFileNameA(&ofn)) {
                    char err[256] = {0};
                    gateway_config_t tmp;
                    gateway_config_init_defaults(&tmp);
                    if (gateway_config_load_yaml(&tmp, file_buf, err, sizeof(err))) {
                        *st->cfg = tmp;
                        safe_copy_w(st->cfg_path, st->cfg_path_cap, file_buf);
                        apply_cfg_to_controls(st);
                    } else {
                        MessageBoxA(hwnd, err[0] ? err : "Errore lettura YAML", "Configurazione", MB_ICONERROR);
                    }
                }
            } else if (id == IDC_BTN_START && st) {
                char path_buf[260] = {0};
                GetWindowTextA(st->ed_cfg, path_buf, sizeof(path_buf));
                if (path_buf[0] && strcmp(path_buf, st->cfg_path) != 0) {
                    char err[256] = {0};
                    gateway_config_t tmp;
                    gateway_config_init_defaults(&tmp);
                    if (!gateway_config_load_yaml(&tmp, path_buf, err, sizeof(err))) {
                        MessageBoxA(hwnd, err[0] ? err : "Impossibile caricare config.yaml", "Errore", MB_ICONERROR);
                        return 0;
                    }
                    *st->cfg = tmp;
                    safe_copy_w(st->cfg_path, st->cfg_path_cap, path_buf);
                }
                GetWindowTextA(st->cb_com, st->cfg->serial_device, sizeof(st->cfg->serial_device));
                GetWindowTextA(st->ed_bind, st->cfg->bind_ip, sizeof(st->cfg->bind_ip));
                char pbuf[16] = {0};
                GetWindowTextA(st->ed_own, pbuf, sizeof(pbuf));
                long p_own = strtol(pbuf, NULL, 10);
                if (p_own >= 1 && p_own <= 65535) st->cfg->port = (uint16_t)p_own;
                GetWindowTextA(st->ed_web, pbuf, sizeof(pbuf));
                long p_web = strtol(pbuf, NULL, 10);
                if (p_web >= 1 && p_web <= 65535) {
                    st->cfg->web_gui.port = (uint16_t)p_web;
                    st->cfg->web_gui.enabled = true;
                }
                st->cfg->dry_run = (SendMessageA(st->chk_dry, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->cfg->verbose = (SendMessageA(st->chk_verb, BM_GETCHECK, 0, 0) == BST_CHECKED);
                if (st->opts) {
                    st->opts->open_browser = (SendMessageA(st->chk_browser, BM_GETCHECK, 0, 0) == BST_CHECKED);
                }
                st->accepted = true;
                st->done = true;
                DestroyWindow(hwnd);
            } else if (id == IDC_BTN_CANCEL && st) {
                st->accepted = false;
                st->done = true;
                DestroyWindow(hwnd);
            }
            return 0;
        }
        case WM_CLOSE:
            if (st) {
                st->accepted = false;
                st->done = true;
            }
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

bool win_launcher_show_dialog(gateway_config_t *cfg, char *config_path_out,
                              size_t config_path_cap, win_launcher_opts_t *opts) {
    if (!cfg || !config_path_out) return false;
    /* Hide console window when launched by double-click */
    HWND hCon = GetConsoleWindow();
    if (hCon) ShowWindow(hCon, SW_HIDE);

    /* Preload config.yaml if present in CWD */
    if (GetFileAttributesA("config.yaml") != INVALID_FILE_ATTRIBUTES) {
        char err[256] = {0};
        if (gateway_config_load_yaml(cfg, "config.yaml", err, sizeof(err))) {
            safe_copy_w(config_path_out, config_path_cap, "config.yaml");
        }
    }

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = launcher_wnd_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = "OwnScsLauncherWnd";
    RegisterClassA(&wc);

    launcher_state_t st;
    memset(&st, 0, sizeof(st));
    st.cfg = cfg;
    st.cfg_path = config_path_out;
    st.cfg_path_cap = config_path_cap;
    st.opts = opts;

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int w = 456, h = 368;
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "OWN-SCSGate Gateway - Avvio",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        (sw - w) / 2, (sh - h) / 2, w, h, NULL, NULL, wc.hInstance, &st);
    if (!hwnd) return false;

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (!st.done && GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return st.accepted;
}

typedef struct {
    char url[128];
    void (*on_stop)(void);
} run_wnd_state_t;

static LRESULT CALLBACK running_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    run_wnd_state_t *rs = (run_wnd_state_t *)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA *)lp;
            rs = (run_wnd_state_t *)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)rs);

            char info[256];
            snprintf(info, sizeof(info), "Gateway attivo in background.\r\nWeb GUI: %s",
                     rs->url[0] ? rs->url : "(disabilitata)");
            HWND lbl = CreateWindowExA(0, "STATIC", info, WS_CHILD | WS_VISIBLE,
                16, 16, 330, 40, hwnd, NULL, NULL, NULL);
            HWND b1 = CreateWindowExA(0, "BUTTON", "Apri Web GUI", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                16, 68, 150, 30, hwnd, (HMENU)IDC_RUN_OPEN, NULL, NULL);
            HWND b2 = CreateWindowExA(0, "BUTTON", "Arresta Gateway", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                180, 68, 160, 30, hwnd, (HMENU)IDC_RUN_STOP, NULL, NULL);
            EnableWindow(b1, rs->url[0] != '\0');
            set_ui_font(lbl);
            set_ui_font(b1);
            set_ui_font(b2);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_RUN_OPEN && rs && rs->url[0]) {
                ShellExecuteA(NULL, "open", rs->url, NULL, NULL, SW_SHOWNORMAL);
            } else if (LOWORD(wp) == IDC_RUN_STOP) {
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (rs && rs->on_stop) rs->on_stop();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

void win_launcher_show_running_window(uint16_t web_port, const char *bind_ip,
                                      bool web_enabled, void (*on_stop)(void)) {
    run_wnd_state_t rs;
    memset(&rs, 0, sizeof(rs));
    rs.on_stop = on_stop;
    if (web_enabled) {
        const char *host = (!bind_ip || !bind_ip[0] || strcmp(bind_ip, "0.0.0.0") == 0) ? "127.0.0.1" : bind_ip;
        snprintf(rs.url, sizeof(rs.url), "http://%s:%u/", host, (unsigned)web_port);
    }

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = running_wnd_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = "OwnScsRunningWnd";
    RegisterClassA(&wc);

    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "OWN-SCSGate Gateway (In esecuzione)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        120, 120, 376, 152, NULL, NULL, wc.hInstance, &rs);
    if (!hwnd) return;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

void win_launcher_error_box(const char *title, const char *msg) {
    MessageBoxA(NULL, msg ? msg : "Errore sconosciuto", title ? title : "OWN-SCSGate", MB_ICONERROR | MB_OK);
}
#else
bool win_launcher_show_dialog(gateway_config_t *cfg, char *config_path_out,
                              size_t config_path_cap, win_launcher_opts_t *opts) {
    (void)cfg; (void)config_path_out; (void)config_path_cap; (void)opts;
    return false;
}
void win_launcher_show_running_window(uint16_t web_port, const char *bind_ip,
                                      bool web_enabled, void (*on_stop)(void)) {
    (void)web_port; (void)bind_ip; (void)web_enabled; (void)on_stop;
}
void win_launcher_error_box(const char *title, const char *msg) {
    (void)title; (void)msg;
}
#endif
