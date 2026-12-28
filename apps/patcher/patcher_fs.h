#ifndef JX_PATCHER_FS_H
#define JX_PATCHER_FS_H
#include <stddef.h>
void patcher_log(const char *format, ...);
void patcher_get_error(char *buffer, size_t capacity, int *error_number);
int patcher_backup_and_patch(void);
int patcher_restore(void);
int patcher_delete_backup(void);
int patcher_backup_exists(void);
#endif
