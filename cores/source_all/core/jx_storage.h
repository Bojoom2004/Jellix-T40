#ifndef JX_STORAGE_H
#define JX_STORAGE_H
#include <stddef.h>
#include <stdint.h>
#include "jx_catalog.h"
#include "jx_profile.h"
#include "jx.h"
#define JX_STORAGE_VERSION 1u
#define JX_STORAGE_MAX_FILE 262144u
typedef struct {
 int (*list)(void *ctx,const char *path,uint32_t index,char *name,size_t cap,int *is_dir,uint32_t *size,uint32_t *mtime);
 int (*read)(void *ctx,const char *path,uint32_t offset,uint8_t *dst,size_t cap,size_t *got);
 int (*write)(void *ctx,const char *path,const uint8_t *src,size_t size);
 int (*rename)(void *ctx,const char *old_path,const char *new_path);
 int (*remove)(void *ctx,const char *path);
 int (*size)(void *ctx,const char *path,uint32_t *size);
 int (*mtime)(void *ctx,const char *path,uint32_t *mtime);
 void *ctx;
} jx_fs_ops;
uint32_t jx_crc32(const void *data,size_t size);
size_t jx_storage_catalog_encode(const jx_catalog *cat,uint8_t *out,size_t cap);
int jx_storage_catalog_decode(jx_catalog *cat,const uint8_t *data,size_t size);
size_t jx_storage_profiles_encode(const jx_profiles *ps,uint8_t *out,size_t cap);
int jx_storage_profiles_decode(jx_profiles *ps,const uint8_t *data,size_t size);
size_t jx_storage_cfg_encode(const jx_cfg *cfg,uint8_t *out,size_t cap);
int jx_storage_cfg_decode(jx_cfg *cfg,const uint8_t *data,size_t size);
int jx_storage_atomic_write(const jx_fs_ops *fs,const char *path,const uint8_t *data,size_t size);
int jx_storage_read_file(const jx_fs_ops *fs,const char *path,uint8_t *out,size_t cap,size_t *size);
#endif
