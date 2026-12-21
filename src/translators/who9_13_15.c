#include "tr_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#endif

const aux_map_t k_aux_map[11] = {
    {0, 0x9A, 0x00}, {1, 0x9A, 0x04}, {2, 0x9A, 0x08},
    {3, 0x9B, 0x00}, {4, 0x9B, 0x04}, {5, 0x9B, 0x08},
    {6, 0x9C, 0x01}, {7, 0x9C, 0x02}, {8, 0x9C, 0x04},
    {9, 0x9A, 0x0C}, {10, 0x9B, 0x0C}
};

bool translate_who9(const own_frame_t *in, own_to_scs_result_t *out) {
    if (in->type != OWN_TYPE_CMD) {
        return false;
    }
    int what = 0, where = 0;
    if (!tr_parse_int_range(in->what, 0, 10, &what)) {
        return false;
    }
    char base_where[64];
    uint8_t bus = 0;
    bool has_bus = false;
    const char *bus_tag = strstr(in->where, "#4#");
    if (bus_tag) {
        size_t blen = (size_t)(bus_tag - in->where);
        int bus_i = 0;
        if (blen == 0 || blen >= sizeof(base_where) ||
            !tr_parse_int_range(bus_tag + 3, 1, 15, &bus_i)) {
            return false;
        }
        memcpy(base_where, in->where, blen);
        base_where[blen] = '\0';
        bus = (uint8_t)bus_i;
        has_bus = true;
    } else {
        snprintf(base_where, sizeof(base_where), "%s", in->where);
    }
    if (!tr_parse_int_range(base_where, 0, 15, &where)) {
        return false;
    }
    for (size_t i = 0; i < sizeof(k_aux_map) / sizeof(k_aux_map[0]); ++i) {
        if (k_aux_map[i].what == (uint8_t)what) {
            uint8_t arg = (uint8_t)(((where & 0x0F) << 4) | k_aux_map[i].sub);
            if (has_bus) {
                scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00,
                              0xB0, 0x00, k_aux_map[i].cmd, arg);
            } else {
                scs_build_std(&out->frames[out->frame_count++], 0xB0, 0x00, k_aux_map[i].cmd, arg);
            }
            return true;
        }
    }
    return false;
}

static time_t s_who13_boot_time = 0;
static long long s_who13_clock_offset = 0;
static int s_who13_tz_code = -1;

static bool who13_is_valid_date(int d, int m, int y) {
    static const int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (y < 2000 || y > 2099 || m < 1 || m > 12 || d < 1) return false;
    int max_d = dim[m - 1];
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0))) max_d = 29;
    return d <= max_d;
}

static bool who13_is_valid_tz(int tz) {
    int sign = tz / 100;
    int hrs = tz % 100;
    return (sign == 0 || sign == 1) && hrs >= 0 && hrs <= 14;
}

static int who13_host_tz_code(void) {
    time_t now = time(NULL);
    struct tm loc, utc;
#ifdef _WIN32
    localtime_s(&loc, &now);
    gmtime_s(&utc, &now);
#else
    localtime_r(&now, &loc);
    gmtime_r(&now, &utc);
#endif
    int day_diff = loc.tm_yday - utc.tm_yday;
    if (loc.tm_year != utc.tm_year) {
        day_diff = (loc.tm_year > utc.tm_year) ? 1 : -1;
    }
    int diff_min = day_diff * 1440 + (loc.tm_hour - utc.tm_hour) * 60 + (loc.tm_min - utc.tm_min);
    int hrs = (diff_min >= 0) ? ((diff_min + 30) / 60) : ((-diff_min + 30) / 60);
    if (hrs > 14) hrs = 14;
    return (diff_min < 0) ? (100 + hrs) : hrs;
}

static void who13_get_net_info(bool *has_ip, uint8_t ip[4], uint8_t mask[4],
                               bool *has_mac, uint8_t mac[6]) {
    *has_ip = false;
    *has_mac = false;
    memset(ip, 0, 4);
    memset(mask, 0, 4);
    memset(mac, 0, 6);
#ifdef _WIN32
    typedef struct {
        ULONG Length;
        DWORD IfIndex;
        void *Next;
        PCHAR AdapterName;
        void *FirstUnicastAddress;
        void *FirstAnycastAddress;
        void *FirstMulticastAddress;
        void *FirstDnsServerAddress;
        PWCHAR DnsSuffix;
        PWCHAR Description;
        PWCHAR FriendlyName;
        BYTE PhysicalAddress[8];
        DWORD PhysicalAddressLength;
        DWORD Flags;
        DWORD Mtu;
        DWORD IfType;
        int OperStatus;
    } MIN_AA;
    typedef struct {
        ULONG Length;
        DWORD Flags;
        void *Next;
        SOCKET_ADDRESS Address;
        int PrefixOrigin;
        int SuffixOrigin;
        int DadState;
        ULONG ValidLifetime;
        ULONG PreferredLifetime;
        ULONG LeaseLifetime;
        UINT8 OnLinkPrefixLength;
    } MIN_UA;
    typedef ULONG (WINAPI *pGetAA)(ULONG, ULONG, PVOID, PVOID, PULONG);
    HMODULE hIp = LoadLibraryA("iphlpapi.dll");
    if (hIp) {
        union { FARPROC fp; pGetAA fn; } u;
        u.fp = GetProcAddress(hIp, "GetAdaptersAddresses");
        if (u.fn) {
            ULONG sz = 32768;
            void *buf = malloc(sz);
            if (buf && u.fn(AF_INET, 0x0010, NULL, buf, &sz) == ERROR_SUCCESS) {
                for (MIN_AA *a = (MIN_AA *)buf; a; a = (MIN_AA *)a->Next) {
                    if (a->OperStatus != 1 || a->IfType == 24) continue; /* UP & non-loopback */
                    for (MIN_UA *ua = (MIN_UA *)a->FirstUnicastAddress; ua; ua = (MIN_UA *)ua->Next) {
                        if (ua->Address.lpSockaddr && ua->Address.lpSockaddr->sa_family == AF_INET) {
                            const struct sockaddr_in *sin = (const struct sockaddr_in *)ua->Address.lpSockaddr;
                            const uint8_t *b = (const uint8_t *)&sin->sin_addr;
                            if (b[0] == 127) continue;
                            memcpy(ip, b, 4);
                            uint8_t pfx = ua->OnLinkPrefixLength;
                            uint32_t m = (pfx == 0) ? 0u : (pfx >= 32 ? 0xFFFFFFFFu : (0xFFFFFFFFu << (32 - pfx)));
                            mask[0] = (uint8_t)((m >> 24) & 0xFF);
                            mask[1] = (uint8_t)((m >> 16) & 0xFF);
                            mask[2] = (uint8_t)((m >> 8) & 0xFF);
                            mask[3] = (uint8_t)(m & 0xFF);
                            *has_ip = true;
                            if (a->PhysicalAddressLength == 6) {
                                memcpy(mac, a->PhysicalAddress, 6);
                                *has_mac = true;
                            }
                            break;
                        }
                    }
                    if (*has_ip) break;
                }
            }
            free(buf);
        }
        FreeLibrary(hIp);
    }
#else
    struct ifaddrs *ifap = NULL;
    char chosen_if[64] = "";
    if (getifaddrs(&ifap) == 0) {
        for (struct ifaddrs *ifa = ifap; ifa; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            if ((ifa->ifa_flags & 0x1u) == 0 || (ifa->ifa_flags & 0x8u) != 0) continue;
            const struct sockaddr_in *sin = (const struct sockaddr_in *)ifa->ifa_addr;
            if (((const uint8_t *)&sin->sin_addr)[0] == 127) continue;
            memcpy(ip, &sin->sin_addr, 4);
            if (ifa->ifa_netmask && ifa->ifa_netmask->sa_family == AF_INET) {
                const struct sockaddr_in *nm = (const struct sockaddr_in *)ifa->ifa_netmask;
                memcpy(mask, &nm->sin_addr, 4);
            }
            snprintf(chosen_if, sizeof(chosen_if), "%s", ifa->ifa_name);
            *has_ip = true;
            break;
        }
        freeifaddrs(ifap);
    }
    if (chosen_if[0] != '\0') {
        char sys_path[128];
        snprintf(sys_path, sizeof(sys_path), "/sys/class/net/%s/address", chosen_if);
        FILE *fp = fopen(sys_path, "r");
        if (fp) {
            unsigned int b[6] = {0};
            if (fscanf(fp, "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6) {
                for (int i = 0; i < 6; ++i) mac[i] = (uint8_t)b[i];
                *has_mac = true;
            }
            fclose(fp);
        }
    }
#endif
    if (!*has_ip) {
        ip[0] = 127; ip[1] = 0; ip[2] = 0; ip[3] = 1;
        mask[0] = 255; mask[1] = 0; mask[2] = 0; mask[3] = 0;
        *has_ip = true;
    }
}

static bool who13_get_kernel_ver(int *v, int *r, int *b) {
    *v = 0; *r = 0; *b = 0;
#ifdef _WIN32
    typedef struct {
        ULONG dwOSVersionInfoSize;
        ULONG dwMajorVersion;
        ULONG dwMinorVersion;
        ULONG dwBuildNumber;
        ULONG dwPlatformId;
        WCHAR szCSDVersion[128];
    } MIN_OSVI;
    typedef LONG (WINAPI *pRtlGV)(MIN_OSVI *);
    HMODULE hNt = GetModuleHandleA("ntdll.dll");
    if (hNt) {
        union { FARPROC fp; pRtlGV fn; } u;
        u.fp = GetProcAddress(hNt, "RtlGetVersion");
        if (u.fn) {
            MIN_OSVI vi;
            memset(&vi, 0, sizeof(vi));
            vi.dwOSVersionInfoSize = sizeof(vi);
            if (u.fn(&vi) == 0) {
                *v = (int)vi.dwMajorVersion;
                *r = (int)vi.dwMinorVersion;
                *b = (int)vi.dwBuildNumber;
                return true;
            }
        }
    }
    return false;
#else
    struct utsname u;
    if (uname(&u) == 0) {
        int matched = sscanf(u.release, "%d.%d.%d", v, r, b);
        return matched >= 2;
    }
    return false;
#endif
}

static bool who13_get_distro_ver(int *v, int *r, int *b) {
#ifdef _WIN32
    return who13_get_kernel_ver(v, r, b);
#else
    *v = 0; *r = 0; *b = 0;
    FILE *fp = fopen("/etc/os-release", "r");
    if (!fp) return false;
    char line[256];
    bool ok = false;
    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "VERSION_ID=", 11) == 0) {
            const char *p = line + 11;
            while (*p == '"' || *p == '\'') ++p;
            int matched = sscanf(p, "%d.%d.%d", v, r, b);
            if (matched >= 1) {
                ok = true;
                break;
            }
        }
    }
    fclose(fp);
    return ok;
#endif
}

size_t who13_build_datetime_frames(scs_frame_t out_frames[2]) {
    if (s_who13_tz_code < 0) {
        s_who13_tz_code = who13_host_tz_code();
    }
    time_t now = (time_t)((long long)time(NULL) + s_who13_clock_offset);
    struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &now);
#else
    localtime_r(&now, &tmv);
#endif
    /* F461/MH202 bt_device: skip 23:50..00:10 midnight window */
    if ((tmv.tm_hour == 23 && tmv.tm_min >= 50) || (tmv.tm_hour == 0 && tmv.tm_min <= 10)) {
        return 0;
    }
    int d = tmv.tm_mday, w = tmv.tm_wday, mo = tmv.tm_mon + 1, y = tmv.tm_year + 1900;
    int h = tmv.tm_hour, m = tmv.tm_min, s = tmv.tm_sec, tz = s_who13_tz_code;
    int cen = y / 100, yr = y % 100;
    uint8_t dd_b = (uint8_t)(((d / 10) << 4) | (d % 10));
    uint8_t wm_b = (uint8_t)(((w & 0x0F) << 4) | (mo & 0x0F));
    uint8_t ce_b = (uint8_t)(((cen / 10) << 4) | (cen % 10));
    uint8_t yr_b = (uint8_t)(((yr / 10) << 4) | (yr % 10));
    uint8_t tz_scs = (uint8_t)((tz >= 100) ? (0x10 | ((tz - 100) & 0x0F)) : (tz & 0x0F));
    uint8_t hh_b = (uint8_t)(((h / 10) << 4) | (h % 10));
    uint8_t mm_b = (uint8_t)(((m / 10) << 4) | (m % 10));
    uint8_t ss_b = (uint8_t)(((s / 10) << 4) | (s % 10));
    scs_build_ext(&out_frames[0], 0xD2, 0x00, 0x09, 0x07, dd_b, wm_b, ce_b, yr_b);
    scs_build_ext(&out_frames[1], 0xD2, 0x00, 0x09, 0x06, hh_b, mm_b, ss_b, tz_scs);
    return 2;
}

bool translate_who13_local(const own_frame_t *in, own_to_scs_result_t *out) {
    if (s_who13_boot_time == 0) {
        s_who13_boot_time = time(NULL);
    }
    if (s_who13_tz_code < 0) {
        s_who13_tz_code = who13_host_tz_code();
    }
    if (in->where[0] != '\0' && strcmp(in->where, "0") != 0 && strcmp(in->where, "#0") != 0) {
        return false;
    }

    if (in->type == OWN_TYPE_DIM_WRITE) {
        int h = 0, m = 0, s = 0, tz = 0, w = 0, d = 1, mo = 1, y = 2000;
        time_t cur_virt = (time_t)((long long)time(NULL) + s_who13_clock_offset);
        struct tm tm_cur;
#ifdef _WIN32
        localtime_s(&tm_cur, &cur_virt);
#else
        localtime_r(&cur_virt, &tm_cur);
#endif
        time_t real_now = time(NULL);
        if (in->dim == 0 && in->val_count == 4) {
            if (!tr_parse_int_range(in->values[0], 0, 23, &h) ||
                !tr_parse_int_range(in->values[1], 0, 59, &m) ||
                !tr_parse_int_range(in->values[2], 0, 59, &s) ||
                !tr_parse_int_range(in->values[3], 0, 199, &tz) ||
                !who13_is_valid_tz(tz)) {
                return false;
            }
            tm_cur.tm_hour = h; tm_cur.tm_min = m; tm_cur.tm_sec = s;
            tm_cur.tm_isdst = -1;
            time_t target = mktime(&tm_cur);
            if (target == (time_t)-1) return false;
            s_who13_clock_offset = (long long)target - (long long)real_now;
            s_who13_tz_code = tz;
            {
                uint8_t tz_scs = (uint8_t)((tz >= 100) ? (0x10 | ((tz - 100) & 0x0F)) : (tz & 0x0F));
                uint8_t hh_b = (uint8_t)(((h / 10) << 4) | (h % 10));
                uint8_t mm_b = (uint8_t)(((m / 10) << 4) | (m % 10));
                uint8_t ss_b = (uint8_t)(((s / 10) << 4) | (s % 10));
                scs_build_ext(&out->frames[out->frame_count++], 0xD2, 0x00, 0x09, 0x06,
                              hh_b, mm_b, ss_b, tz_scs);
            }
            out->handled_locally = true;
            snprintf(out->local_event, sizeof(out->local_event),
                     "*#13**#0*%02d*%02d*%02d*%03d##", h, m, s, tz);
            snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_ACK);
            return true;
        }
        if (in->dim == 1 && in->val_count == 4) {
            if (!tr_parse_int_range(in->values[0], 0, 6, &w) ||
                !tr_parse_int_range(in->values[1], 1, 31, &d) ||
                !tr_parse_int_range(in->values[2], 1, 12, &mo) ||
                !tr_parse_int_range(in->values[3], 2000, 2099, &y) ||
                !who13_is_valid_date(d, mo, y)) {
                return false;
            }
            tm_cur.tm_mday = d; tm_cur.tm_mon = mo - 1; tm_cur.tm_year = y - 1900;
            tm_cur.tm_isdst = -1;
            time_t target = mktime(&tm_cur);
            if (target == (time_t)-1) return false;
            s_who13_clock_offset = (long long)target - (long long)real_now;
            {
                int cen = y / 100, yr = y % 100;
                uint8_t dd_b = (uint8_t)(((d / 10) << 4) | (d % 10));
                uint8_t wm_b = (uint8_t)(((w & 0x0F) << 4) | (mo & 0x0F));
                uint8_t ce_b = (uint8_t)(((cen / 10) << 4) | (cen % 10));
                uint8_t yr_b = (uint8_t)(((yr / 10) << 4) | (yr % 10));
                scs_build_ext(&out->frames[out->frame_count++], 0xD2, 0x00, 0x09, 0x07,
                              dd_b, wm_b, ce_b, yr_b);
            }
            out->handled_locally = true;
            snprintf(out->local_event, sizeof(out->local_event),
                     "*#13**#1*%02d*%02d*%02d*%04d##", w, d, mo, y);
            snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_ACK);
            return true;
        }
        if (in->dim == 22 && in->val_count == 8) {
            if (!tr_parse_int_range(in->values[0], 0, 23, &h) ||
                !tr_parse_int_range(in->values[1], 0, 59, &m) ||
                !tr_parse_int_range(in->values[2], 0, 59, &s) ||
                !tr_parse_int_range(in->values[3], 0, 199, &tz) ||
                !who13_is_valid_tz(tz) ||
                !tr_parse_int_range(in->values[4], 0, 6, &w) ||
                !tr_parse_int_range(in->values[5], 1, 31, &d) ||
                !tr_parse_int_range(in->values[6], 1, 12, &mo) ||
                !tr_parse_int_range(in->values[7], 2000, 2099, &y) ||
                !who13_is_valid_date(d, mo, y)) {
                return false;
            }
            tm_cur.tm_hour = h; tm_cur.tm_min = m; tm_cur.tm_sec = s;
            tm_cur.tm_mday = d; tm_cur.tm_mon = mo - 1; tm_cur.tm_year = y - 1900;
            tm_cur.tm_isdst = -1;
            time_t target = mktime(&tm_cur);
            if (target == (time_t)-1) return false;
            s_who13_clock_offset = (long long)target - (long long)real_now;
            s_who13_tz_code = tz;
            {
                uint8_t tz_scs = (uint8_t)((tz >= 100) ? (0x10 | ((tz - 100) & 0x0F)) : (tz & 0x0F));
                uint8_t hh_b = (uint8_t)(((h / 10) << 4) | (h % 10));
                uint8_t mm_b = (uint8_t)(((m / 10) << 4) | (m % 10));
                uint8_t ss_b = (uint8_t)(((s / 10) << 4) | (s % 10));
                int cen = y / 100, yr = y % 100;
                uint8_t dd_b = (uint8_t)(((d / 10) << 4) | (d % 10));
                uint8_t wm_b = (uint8_t)(((w & 0x0F) << 4) | (mo & 0x0F));
                uint8_t ce_b = (uint8_t)(((cen / 10) << 4) | (cen % 10));
                uint8_t yr_b = (uint8_t)(((yr / 10) << 4) | (yr % 10));
                scs_build_ext(&out->frames[out->frame_count++], 0xD2, 0x00, 0x09, 0x06,
                              hh_b, mm_b, ss_b, tz_scs);
                scs_build_ext(&out->frames[out->frame_count++], 0xD2, 0x00, 0x09, 0x07,
                              dd_b, wm_b, ce_b, yr_b);
            }
            out->handled_locally = true;
            snprintf(out->local_event, sizeof(out->local_event),
                     "*#13**#22*%02d*%02d*%02d*%03d*%02d*%02d*%02d*%04d##",
                     h, m, s, tz, w, d, mo, y);
            snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_ACK);
            return true;
        }
        return false;
    }

    if (in->type == OWN_TYPE_CMD) {
        int what = 0;
        if (!tr_parse_int_range(in->what, 0, 99, &what)) return false;
        if (what == 29) {
            out->handled_locally = true;
            snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_ACK);
            snprintf(out->local_event, sizeof(out->local_event), "*13*29*##");
            return true;
        }
        if (what == 35) {
            out->handled_locally = true;
            snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_ACK);
            return true;
        }
        return false;
    }

    if (in->type != OWN_TYPE_DIM_REQ) {
        return false;
    }
    time_t now = (time_t)((long long)time(NULL) + s_who13_clock_offset);
    struct tm tm_now;
#ifdef _WIN32
    localtime_s(&tm_now, &now);
#else
    localtime_r(&now, &tm_now);
#endif
    out->handled_locally = true;
    switch (in->dim) {
        case 0:
            snprintf(out->local_reply, sizeof(out->local_reply),
                     "*#13**0*%02d*%02d*%02d*%03d##*#*1##",
                     tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec, s_who13_tz_code);
            return true;
        case 1:
            snprintf(out->local_reply, sizeof(out->local_reply),
                     "*#13**1*%02d*%02d*%02d*%04d##*#*1##",
                     tm_now.tm_wday, tm_now.tm_mday, tm_now.tm_mon + 1, tm_now.tm_year + 1900);
            return true;
        case 10: {
            bool has_ip = false, has_mac = false;
            uint8_t ip[4], mask[4], mac[6];
            who13_get_net_info(&has_ip, ip, mask, &has_mac, mac);
            snprintf(out->local_reply, sizeof(out->local_reply),
                     "*#13**10*%u*%u*%u*%u##*#*1##", ip[0], ip[1], ip[2], ip[3]);
            return true;
        }
        case 11: {
            bool has_ip = false, has_mac = false;
            uint8_t ip[4], mask[4], mac[6];
            who13_get_net_info(&has_ip, ip, mask, &has_mac, mac);
            snprintf(out->local_reply, sizeof(out->local_reply),
                     "*#13**11*%u*%u*%u*%u##*#*1##", mask[0], mask[1], mask[2], mask[3]);
            return true;
        }
        case 12: {
            bool has_ip = false, has_mac = false;
            uint8_t ip[4], mask[4], mac[6];
            who13_get_net_info(&has_ip, ip, mask, &has_mac, mac);
            if (!has_mac) {
                snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_NACK);
                return true;
            }
            snprintf(out->local_reply, sizeof(out->local_reply),
                     "*#13**12*%u*%u*%u*%u*%u*%u##*#*1##",
                     mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            return true;
        }
        case 15:
            snprintf(out->local_reply, sizeof(out->local_reply), "*#13**15*250##*#*1##");
            return true;
        case 16:
            snprintf(out->local_reply, sizeof(out->local_reply), "*#13**16*2*0*11##*#*1##");
            return true;
        case 17:
            snprintf(out->local_reply, sizeof(out->local_reply), "*#13**17*1*0*0##*#*1##");
            return true;
        case 19: {
            long long up = (long long)time(NULL) - (long long)s_who13_boot_time;
            if (up < 0) up = 0;
            int days = (int)(up / 86400);
            int hrs  = (int)((up % 86400) / 3600);
            int mins = (int)((up % 3600) / 60);
            int secs = (int)(up % 60);
            snprintf(out->local_reply, sizeof(out->local_reply),
                     "*#13**19*%02d*%02d*%02d*%02d##*#*1##", days, hrs, mins, secs);
            return true;
        }
        case 22:
            snprintf(out->local_reply, sizeof(out->local_reply),
                     "*#13**22*%02d*%02d*%02d*%03d*%02d*%02d*%02d*%04d##*#*1##",
                     tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec, s_who13_tz_code,
                     tm_now.tm_wday, tm_now.tm_mday, tm_now.tm_mon + 1, tm_now.tm_year + 1900);
            return true;
        case 23: {
            int kv = 0, kr = 0, kb = 0;
            if (!who13_get_kernel_ver(&kv, &kr, &kb)) {
                snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_NACK);
                return true;
            }
            snprintf(out->local_reply, sizeof(out->local_reply), "*#13**23*%d*%d*%d##*#*1##", kv, kr, kb);
            return true;
        }
        case 24: {
            int dv = 0, dr = 0, db = 0;
            if (!who13_get_distro_ver(&dv, &dr, &db)) {
                snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_NACK);
                return true;
            }
            snprintf(out->local_reply, sizeof(out->local_reply), "*#13**24*%d*%d*%d##*#*1##", dv, dr, db);
            return true;
        }
        default:
            out->handled_locally = false;
            return false;
    }
}

bool translate_who0_who15(const own_frame_t *in, own_to_scs_result_t *out) {
    if (in->type != OWN_TYPE_CMD && !(in->who == 0 && in->type == OWN_TYPE_STATUS_REQ)) {
        return false;
    }

    if (in->who == 0) {
        char base_where[64];
        uint8_t bus = 0;
        bool has_bus = false;
        const char *bus_tag = strstr(in->where, "#4#");
        if (bus_tag) {
            size_t blen = (size_t)(bus_tag - in->where);
            int bus_i = 0;
            if (blen == 0 || blen >= sizeof(base_where) ||
                !tr_parse_int_range(bus_tag + 3, 1, 15, &bus_i)) {
                return false;
            }
            memcpy(base_where, in->where, blen);
            base_where[blen] = '\0';
            bus = (uint8_t)bus_i;
            has_bus = true;
        } else {
            if (strlen(in->where) >= sizeof(base_where)) return false;
            memcpy(base_where, in->where, strlen(in->where) + 1);
        }
        int where = 0;
        uint8_t addr_b = 0;
        bool is_grp = false, is_area = false, is_gen = false;
        if (tr_parse_scs_addr(base_where, &addr_b, &is_grp, &is_area, &is_gen) &&
            !is_grp && !is_area && !is_gen) {
            where = addr_b;
        } else if (!tr_parse_int_range(base_where, 0, 255, &where)) {
            return false;
        }

        if (in->type == OWN_TYPE_STATUS_REQ) {
            if (has_bus) {
                scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00,
                              (uint8_t)where, 0x00, 0x1C, 0x80);
            } else {
                scs_build_std(&out->frames[out->frame_count++], (uint8_t)where, 0x00, 0x1C, 0x80);
            }
            return true;
        }
        if (in->type != OWN_TYPE_CMD) {
            return false;
        }
        uint8_t cmd = 0x14, arg = 0;
        int w_base = 0, w_sub = 0;
        if (tr_parse_two_ints(in->what, '#', 40, 42, 1, 31, &w_base, &w_sub)) {
            /* MH202 libplug_scenarios_tr: 40#N -> 0x40+N, 41#N -> 0x60+N, 42#N -> 0x20+N (1..31) */
            cmd = 0x1C;
            uint8_t base = (w_base == 40) ? 0x40 : (w_base == 41 ? 0x60 : 0x20);
            arg = (uint8_t)(base + (uint8_t)w_sub);
        } else {
            int what = 0;
            if (!tr_parse_int_range(in->what, 0, 44, &what)) return false;
            if (what == 40) {
                cmd = 0x1C;
                arg = 0x40;
            } else if (what == 41) {
                cmd = 0x1C;
                arg = 0x60;
            } else if (what == 42) {
                cmd = 0x1C;
                arg = 0x00;
            } else if (what == 43) {
                cmd = 0x1C;
                arg = 0xFF; /* Lock scenarios central unit */
            } else if (what == 44) {
                cmd = 0x1C;
                arg = 0xE0; /* Unlock scenarios central unit */
            } else if (what >= 0 && what <= 31) {
                cmd = 0x14;
                arg = (uint8_t)what;
            } else {
                return false;
            }
        }
        if (has_bus) {
            scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00,
                          (uint8_t)where, 0x00, cmd, arg);
        } else {
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)where, 0x00, cmd, arg);
        }
        return true;
    }

    /* CEN WHO=15: supports 2-digit ("11"), 4-digit ("0512", "1001", "0001"), and #4#XX bus */
    uint8_t addr = 0, bus = 0;
    bool is_grp = false, is_area = false, is_gen = false, has_bus = false;
    if (!tr_parse_where_with_bus(in->where, &addr, &is_grp, &is_area, &is_gen, &bus, &has_bus) ||
        is_grp || is_gen) {
        return false;
    }

    int btn = 0, mode = 0;
    uint8_t cmd = 0x14, arg = 0;
    if (tr_parse_two_ints(in->what, '#', 0, 31, 1, 7, &btn, &mode)) {
        if (mode <= 3) {
            cmd = 0x10;
            arg = (uint8_t)((mode << 5) | (btn & 0x1F));
        } else {
            cmd = 0x11;
            arg = (uint8_t)(((mode - 3) << 5) | (btn & 0x1F));
        }
    } else if (tr_parse_int_range(in->what, 0, 255, &btn)) {
        cmd = 0x14;
        arg = (uint8_t)btn;
    } else {
        return false;
    }

    if (has_bus) {
        scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00, 0xCD, addr, cmd, arg);
    } else {
        scs_build_std(&out->frames[out->frame_count++], 0xCD, addr, cmd, arg);
    }
    return true;
}
