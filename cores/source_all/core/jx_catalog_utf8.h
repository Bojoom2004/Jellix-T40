#ifndef JX_CATALOG_UTF8_H
#define JX_CATALOG_UTF8_H
#include "jx_catalog.h"
#include "jx_storage.h"
/* Stable, allocation-free name ordering for ASCII + Russian UTF-8. */
int jx_catalog_utf8_compare(const char *a, const char *b);
void jx_catalog_sort_utf8(jx_catalog *catalog);
/* 1 = duplicate found, 0 = none, -1 = target/read error. Other unreadable entries are skipped. */
int jx_catalog_find_duplicate(const jx_fs_ops *fs, const jx_catalog *catalog,
                              uint32_t target_id, uint32_t *duplicate_id);
#endif
