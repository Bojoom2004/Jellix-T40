#ifndef JX_PATCHER_FS_H
#define JX_PATCHER_FS_H
void patcher_log(const char *format, ...);\nint patcher_backup_and_patch(void);
int patcher_restore(void);
int patcher_delete_backup(void);
int patcher_backup_exists(void);
#endif
