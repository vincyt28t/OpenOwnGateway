#include "vct_db.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
typedef CRITICAL_SECTION vct_db_mutex_t;
#define vdb_lock(m)   EnterCriticalSection(m)
#define vdb_unlock(m) LeaveCriticalSection(m)
static void vdb_mutex_init(vct_db_mutex_t *m) { InitializeCriticalSection(m); }
#else
#include <pthread.h>
typedef pthread_mutex_t vct_db_mutex_t;
#define vdb_lock(m)   pthread_mutex_lock(m)
#define vdb_unlock(m) pthread_mutex_unlock(m)
static void vdb_mutex_init(vct_db_mutex_t *m) { pthread_mutex_init(m, NULL); }
#endif

static vct_db_mutex_t g_db_mutex;
static bool g_db_mutex_inited = false;
static sqlite3 *g_db = NULL;
static char g_db_path[260] = {0};

static void ensure_mutex(void) {
    if (!g_db_mutex_inited) {
        vdb_mutex_init(&g_db_mutex);
        g_db_mutex_inited = true;
    }
}

static bool exec_sql_locked(const char *sql) {
    if (!g_db || !sql) return false;
    char *err = NULL;
    int rc = sqlite3_exec(g_db, sql, NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        if (err) {
            fprintf(stderr, "[vct_db] SQL error: %s\n", err);
            sqlite3_free(err);
        }
        return false;
    }
    return true;
}

bool vct_db_open(const char *path, int retention_days) {
    if (!path || !path[0]) return false;
    ensure_mutex();
    vdb_lock(&g_db_mutex);
    if (g_db) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
    int rc = sqlite3_open_v2(path, &g_db,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                             NULL);
    if (rc != SQLITE_OK || !g_db) {
        fprintf(stderr, "[vct_db] Failed to open %s: %s\n",
                path, g_db ? sqlite3_errmsg(g_db) : "out of memory");
        if (g_db) {
            sqlite3_close(g_db);
            g_db = NULL;
        }
        vdb_unlock(&g_db_mutex);
        return false;
    }

    snprintf(g_db_path, sizeof(g_db_path), "%s", path);
    sqlite3_busy_timeout(g_db, 5000);
    exec_sql_locked("PRAGMA journal_mode=WAL;");
    exec_sql_locked("PRAGMA synchronous=NORMAL;");
    bool ok = exec_sql_locked(
        "CREATE TABLE IF NOT EXISTS vct_events ("
        "  id       INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  ts_ms    INTEGER NOT NULL,"
        "  type     TEXT    NOT NULL,"
        "  src_addr INTEGER NOT NULL,"
        "  dst_addr INTEGER NOT NULL,"
        "  message  TEXT    NOT NULL,"
        "  raw_own  TEXT    NOT NULL"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_vct_ts   ON vct_events(ts_ms DESC);"
        "CREATE INDEX IF NOT EXISTS idx_vct_type ON vct_events(type);"
        "CREATE INDEX IF NOT EXISTS idx_vct_src  ON vct_events(src_addr);"
        "CREATE INDEX IF NOT EXISTS idx_vct_dst  ON vct_events(dst_addr);"
    );

    if (ok && retention_days > 0) {
        int64_t cutoff = (int64_t)time(NULL) * 1000LL - (int64_t)retention_days * 86400000LL;
        sqlite3_stmt *st = NULL;
        if (sqlite3_prepare_v2(g_db, "DELETE FROM vct_events WHERE ts_ms < ?1;", -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_int64(st, 1, cutoff);
            sqlite3_step(st);
            sqlite3_finalize(st);
        }
    }

    vdb_unlock(&g_db_mutex);
    return ok;
}

void vct_db_close(void) {
    ensure_mutex();
    vdb_lock(&g_db_mutex);
    if (g_db) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
    vdb_unlock(&g_db_mutex);
}

bool vct_db_is_open(void) {
    ensure_mutex();
    vdb_lock(&g_db_mutex);
    bool open = (g_db != NULL);
    vdb_unlock(&g_db_mutex);
    return open;
}

const char *vct_db_get_path(void) {
    return g_db_path;
}

bool vct_db_insert(int64_t ts_ms, const char *type, int src_addr, int dst_addr,
                   const char *msg, const char *raw_own) {
    ensure_mutex();
    vdb_lock(&g_db_mutex);
    if (!g_db) {
        vdb_unlock(&g_db_mutex);
        return false;
    }
    static const char *sql =
        "INSERT INTO vct_events(ts_ms, type, src_addr, dst_addr, message, raw_own) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6);";
    sqlite3_stmt *st = NULL;
    bool ok = false;
    if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, ts_ms);
        sqlite3_bind_text(st, 2, type ? type : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 3, src_addr);
        sqlite3_bind_int(st, 4, dst_addr);
        sqlite3_bind_text(st, 5, msg ? msg : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 6, raw_own ? raw_own : "", -1, SQLITE_TRANSIENT);
        ok = (sqlite3_step(st) == SQLITE_DONE);
        sqlite3_finalize(st);
    }
    vdb_unlock(&g_db_mutex);
    return ok;
}

bool vct_db_prune_older_than_days(int retention_days) {
    if (retention_days <= 0) return true;
    ensure_mutex();
    vdb_lock(&g_db_mutex);
    if (!g_db) {
        vdb_unlock(&g_db_mutex);
        return false;
    }
    int64_t cutoff = (int64_t)time(NULL) * 1000LL - (int64_t)retention_days * 86400000LL;
    sqlite3_stmt *st = NULL;
    bool ok = false;
    if (sqlite3_prepare_v2(g_db, "DELETE FROM vct_events WHERE ts_ms < ?1;", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, cutoff);
        ok = (sqlite3_step(st) == SQLITE_DONE);
        sqlite3_finalize(st);
    }
    vdb_unlock(&g_db_mutex);
    return ok;
}

bool vct_db_clear(void) {
    ensure_mutex();
    vdb_lock(&g_db_mutex);
    bool ok = exec_sql_locked("DELETE FROM vct_events;");
    vdb_unlock(&g_db_mutex);
    return ok;
}

int vct_db_count_total(void) {
    ensure_mutex();
    vdb_lock(&g_db_mutex);
    if (!g_db) {
        vdb_unlock(&g_db_mutex);
        return 0;
    }
    int total = 0;
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_db, "SELECT COUNT(*) FROM vct_events;", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) {
            total = sqlite3_column_int(st, 0);
        }
        sqlite3_finalize(st);
    }
    vdb_unlock(&g_db_mutex);
    return total;
}

static void bind_filters(sqlite3_stmt *st, const char *type_filter, int unit_filter,
                         int64_t from_ms, int64_t to_ms, int *next_idx) {
    int idx = 1;
    if (type_filter && type_filter[0]) {
        sqlite3_bind_text(st, idx++, type_filter, -1, SQLITE_TRANSIENT);
    }
    if (unit_filter >= 0) {
        sqlite3_bind_int(st, idx++, unit_filter);
        sqlite3_bind_int(st, idx++, unit_filter);
    }
    if (from_ms > 0) {
        sqlite3_bind_int64(st, idx++, from_ms);
    }
    if (to_ms > 0) {
        sqlite3_bind_int64(st, idx++, to_ms);
    }
    if (next_idx) *next_idx = idx;
}

cJSON *vct_db_query_json(int limit, int offset, const char *type_filter,
                         int unit_filter, int64_t from_ms, int64_t to_ms,
                         int *total_out) {
    if (total_out) *total_out = 0;
    if (limit <= 0) limit = 100;
    if (limit > 1000) limit = 1000;
    if (offset < 0) offset = 0;

    cJSON *arr = cJSON_CreateArray();
    ensure_mutex();
    vdb_lock(&g_db_mutex);
    if (!g_db) {
        vdb_unlock(&g_db_mutex);
        return arr;
    }

    char where[256] = " WHERE 1=1";
    size_t wlen = strlen(where);
    if (type_filter && type_filter[0]) {
        wlen += (size_t)snprintf(where + wlen, sizeof(where) - wlen, " AND type = ?");
    }
    if (unit_filter >= 0) {
        wlen += (size_t)snprintf(where + wlen, sizeof(where) - wlen, " AND (src_addr = ? OR dst_addr = ?)");
    }
    if (from_ms > 0) {
        wlen += (size_t)snprintf(where + wlen, sizeof(where) - wlen, " AND ts_ms >= ?");
    }
    if (to_ms > 0) {
        wlen += (size_t)snprintf(where + wlen, sizeof(where) - wlen, " AND ts_ms <= ?");
    }

    char count_sql[384];
    snprintf(count_sql, sizeof(count_sql), "SELECT COUNT(*) FROM vct_events%s;", where);
    sqlite3_stmt *cst = NULL;
    if (sqlite3_prepare_v2(g_db, count_sql, -1, &cst, NULL) == SQLITE_OK) {
        bind_filters(cst, type_filter, unit_filter, from_ms, to_ms, NULL);
        if (sqlite3_step(cst) == SQLITE_ROW && total_out) {
            *total_out = sqlite3_column_int(cst, 0);
        }
        sqlite3_finalize(cst);
    }

    char sql[512];
    snprintf(sql, sizeof(sql),
             "SELECT id, ts_ms, type, src_addr, dst_addr, message, raw_own "
             "FROM vct_events%s ORDER BY ts_ms DESC, id DESC LIMIT ? OFFSET ?;",
             where);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) == SQLITE_OK) {
        int next_idx = 1;
        bind_filters(st, type_filter, unit_filter, from_ms, to_ms, &next_idx);
        sqlite3_bind_int(st, next_idx++, limit);
        sqlite3_bind_int(st, next_idx++, offset);
        while (sqlite3_step(st) == SQLITE_ROW) {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddNumberToObject(o, "id", (double)sqlite3_column_int64(st, 0));
            cJSON_AddNumberToObject(o, "ts_ms", (double)sqlite3_column_int64(st, 1));
            const char *tp = (const char *)sqlite3_column_text(st, 2);
            cJSON_AddStringToObject(o, "type", tp ? tp : "");
            cJSON_AddNumberToObject(o, "src_addr", sqlite3_column_int(st, 3));
            cJSON_AddNumberToObject(o, "dst_addr", sqlite3_column_int(st, 4));
            const char *ms = (const char *)sqlite3_column_text(st, 5);
            cJSON_AddStringToObject(o, "message", ms ? ms : "");
            const char *ro = (const char *)sqlite3_column_text(st, 6);
            cJSON_AddStringToObject(o, "raw_own", ro ? ro : "");
            cJSON_AddItemToArray(arr, o);
        }
        sqlite3_finalize(st);
    }

    vdb_unlock(&g_db_mutex);
    return arr;
}
