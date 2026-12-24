#ifndef JX_SCANNER_H
#define JX_SCANNER_H
#include "jx_storage.h"
#define JX_SCANNER_MAX_DEPTH 16
typedef struct { const char *extension; const char *platform; } jx_scanner_platform;
typedef struct { uint32_t files, inserted, errors, skipped; } jx_scan_result;
uint32_t jx_scanner_id(const char *relative_path);
int jx_scanner_scan(const jx_fs_ops *fs,const char *root,jx_catalog *catalog,
                    const jx_scanner_platform *platforms,size_t platform_count,
                    jx_scan_result *result);
#endif
