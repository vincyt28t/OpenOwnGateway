#ifndef VCT_DB_H
#define VCT_DB_H

#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opens/creates the SQLite Intercom events database in WAL mode.
 * Applies optional retention pruning (retention_days > 0).
 */
bool vct_db_open(const char *path, int retention_days);
void vct_db_close(void);
bool vct_db_is_open(void);

bool vct_db_insert(int64_t ts_ms, const char *type, int src_addr, int dst_addr,
                   const char *msg, const char *raw_own);

bool vct_db_prune_older_than_days(int retention_days);
bool vct_db_clear(void);
int vct_db_count_total(void);
const char *vct_db_get_path(void);

/* Queries events newest-first with optional filters:
 * - type_filter: NULL/"" = all
 * - unit_filter: < 0 = all, otherwise matches src_addr OR dst_addr
 * - from_ms / to_ms: <= 0 = unbounded
 * Returns a cJSON array of event objects; writes total matching rows to *total_out.
 */
cJSON *vct_db_query_json(int limit, int offset, const char *type_filter,
                         int unit_filter, int64_t from_ms, int64_t to_ms,
                         int *total_out);

#ifdef __cplusplus
}
#endif

#endif /* VCT_DB_H */
