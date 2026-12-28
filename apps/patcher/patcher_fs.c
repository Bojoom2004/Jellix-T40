#include "patcher_fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <stat.h>
#include <sys/types.h>

#define COPY_BUF_SIZE 65536
#define MAX_PATCH_SIZE (4u * 1024u * 1024u)
#define PATH_CAP 512
#define OLD_PATH "/mnt/diska/apps/launcher/launcher.app"
#define NEW_PATH "/mnt/card/jellix/launcher.app"
#define MANAGER_PATH "/mnt/diska/apps/manager/manager.app"
#define BACKUP_DIR "/mnt/card/bekp"
#define BACKUP_DISK "/mnt/card/bekp/diska"
#define BACKUP_MANAGER "/mnt/card/bekp/manager.app.bak"


static char copy_buffer[COPY_BUF_SIZE];
static char last_error[160];
static int last_error_number;

void patcher_log(const char *format, ...)
{
    char line[512];
    va_list ap;
    int fd;
    int n;
    const char *paths[] = { "/mnt/card/patcher.log", "/mnt/diska/patcher.log" };
    int i;
    va_start(ap, format);
    n = vsnprintf(line, sizeof(line) - 2, format, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(line) - 3) n = (int)sizeof(line) - 3;
    line[n++] = '\n';
    for (i = 0; i < 2; ++i) {
        fd = open(paths[i], O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd >= 0) {
            (void)write(fd, line, (size_t)n);
            close(fd);
            return;
        }
    }
    printf("PATCHER LOG ERROR: cannot open SD or internal log (errno=%d)\n", errno);
}


static void report_error(const char *where)
{
    int saved_errno = errno ? errno : EIO;
    snprintf(last_error, sizeof(last_error), "%s", where ? where : "unknown");
    last_error_number = saved_errno;
    printf("%s: errno=%d\n", where ? where : "unknown", saved_errno);
}

static void report_fallback_error(const char *where)
{
    if (!last_error[0]) {
        if (!errno) errno = EIO;
        report_error(where);
    }
}

void patcher_get_error(char *buffer, unsigned int capacity, int *error_number)
{
    if (buffer && capacity)
        snprintf(buffer, capacity, "%s", last_error[0] ? last_error : "unknown error");
    if (error_number)
        *error_number = last_error_number;
}

static int join_path(char *out, size_t capacity,
                     const char *directory, const char *name)
{
    int length = snprintf(out, capacity, "%s/%s", directory, name);

    if (length < 0 || (size_t)length >= capacity) {
        errno = ENAMETOOLONG;
        report_error("path");
        return -1;
    }
    return 0;
}

static int write_all(int fd, const void *buffer, size_t length)
{
    const char *cursor = (const char *)buffer;

    while (length > 0) {
        ssize_t written = write(fd, cursor, length);

        if (written < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (written == 0) {
            errno = EIO;
            return -1;
        }

        cursor += written;
        length -= (size_t)written;
    }
    return 0;
}

static int copy_file(const char *source, const char *destination)
{
    int input_fd = -1;
    int output_fd = -1;
    int result = -1;
    struct stat source_status;

    input_fd = open(source, O_RDONLY);
    if (input_fd < 0) {
        report_error(source);
        return -1;
    }

    if (fstat(input_fd, &source_status) != 0) {
        report_error(source);
        close(input_fd);
        return -1;
    }

    output_fd = open(destination, O_WRONLY | O_CREAT | O_TRUNC,
                      source_status.st_mode & 0777);
    if (output_fd < 0) {
        report_error(destination);
        close(input_fd);
        return -1;
    }

    for (;;) {
        ssize_t count = read(input_fd, copy_buffer, sizeof(copy_buffer));

        if (count < 0) {
            if (errno == EINTR)
                continue;
            report_error(source);
            break;
        }
        if (count == 0) {
            result = 0;
            break;
        }
        if (write_all(output_fd, copy_buffer, (size_t)count) != 0) {
            report_error(destination);
            break;
        }
    }

    if (close(input_fd) != 0) {
        report_error(source);
        result = -1;
    }
    if (close(output_fd) != 0) {
        report_error(destination);
        result = -1;
    }
    return result;
}

static int copy_directory(const char *source, const char *destination)
{
    DIR *directory;
    struct dirent *entry;
    struct stat status;
    char source_path[PATH_CAP];
    char destination_path[PATH_CAP];

    if (mkdir(destination, 0755) != 0 && errno != EEXIST) {
        report_error(destination);
        return -1;
    }

    directory = opendir(source);
    if (directory == NULL) {
        report_error(source);
        return -1;
    }

    for (;;) {
        errno = 0;
        entry = readdir(directory);
        if (entry == NULL) {
            if (errno != 0) {
                report_error(source);
                closedir(directory);
                return -1;
            }
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0)
            continue;

        if (join_path(source_path, sizeof(source_path),
                      source, entry->d_name) != 0 ||
            join_path(destination_path, sizeof(destination_path),
                      destination, entry->d_name) != 0) {
            closedir(directory);
            return -1;
        }

        if (stat(source_path, &status) != 0) {
            report_error(source_path);
            closedir(directory);
            return -1;
        }

        if (S_ISDIR(status.st_mode)) {
            if (copy_directory(source_path, destination_path) != 0) {
                closedir(directory);
                return -1;
            }
        } else if (S_ISREG(status.st_mode)) {
            if (copy_file(source_path, destination_path) != 0) {
                closedir(directory);
                return -1;
            }
        } else {
            errno = EINVAL;
            report_error(source_path);
            closedir(directory);
            return -1;
        }
    }

    closedir(directory);
    return 0;
}

static int remove_tree(const char *path)
{
    DIR *directory = opendir(path);
    struct dirent *entry;
    struct stat status;
    char child_path[PATH_CAP];

    if (directory == NULL) {
        report_error(path);
        return -1;
    }

    while ((entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0)
            continue;

        if (join_path(child_path, sizeof(child_path),
                      path, entry->d_name) != 0) {
            closedir(directory);
            return -1;
        }

        if (stat(child_path, &status) != 0) {
            report_error(child_path);
            closedir(directory);
            return -1;
        }

        if (S_ISDIR(status.st_mode)) {
            if (remove_tree(child_path) != 0) {
                closedir(directory);
                return -1;
            }
        } else if (S_ISREG(status.st_mode)) {
            if (remove(child_path) != 0) {
                report_error(child_path);
                closedir(directory);
                return -1;
            }
        } else {
            printf("Unsupported file type: %s\n", child_path);
            errno = EINVAL;
            closedir(directory);
            return -1;
        }
    }

    closedir(directory);
    if (rmdir(path) != 0) {
        report_error(path);
        return -1;
    }
    return 0;
}

extern const unsigned char manager_original_blob[];
extern const unsigned int manager_original_blob_size;
extern const unsigned char manager_patched_blob[];
extern const unsigned int manager_patched_blob_size;

static int read_all(int fd, void *buffer, size_t length)
{
    unsigned char *cursor = (unsigned char *)buffer;

    while (length > 0) {
        ssize_t count = read(fd, cursor, length);
        if (count < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (count == 0) {
            errno = EIO;
            return -1;
        }
        cursor += count;
        length -= (size_t)count;
    }
    return 0;
}

/*
 * The stock manager.app is firmware-packed. The build-time repacker
 * reconstructs the same ELF as a normal, uncompressed MIPS executable.
 * This code verifies the exact stock binary before replacing it, so a
 * different firmware revision is never overwritten by a mismatched image.
 */
static int patch_manager(void)
{
    int fd = -1;
    int out_fd = -1;
    int result = -1;
    struct stat status;
    unsigned char *current = NULL;
    char temp_path[PATH_CAP];
    int path_length;

    fd = open(MANAGER_PATH, O_RDONLY);
    if (fd < 0) {
        report_error(MANAGER_PATH);
        return -1;
    }

    if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) ||
        status.st_size != (off_t)manager_original_blob_size) {
        errno = EINVAL;
        report_error("manager.app is not the supported stock revision");
        goto cleanup;
    }

    current = (unsigned char *)malloc(manager_original_blob_size);
    if (current == NULL) {
        report_error("malloc original manager");
        goto cleanup;
    }

    if (read_all(fd, current, manager_original_blob_size) != 0) {
        report_error("read original manager");
        goto cleanup;
    }
    if (close(fd) != 0) {
        fd = -1;
        report_error("close original manager");
        goto cleanup;
    }
    fd = -1;

    if (memcmp(current, manager_original_blob, manager_original_blob_size) != 0) {
        errno = EINVAL;
        report_error("manager.app differs from verified stock image; not patching");
        goto cleanup;
    }

    path_length = snprintf(temp_path, sizeof(temp_path), "%s.jellix.tmp",
                           MANAGER_PATH);
    if (path_length < 0 || (size_t)path_length >= sizeof(temp_path)) {
        errno = ENAMETOOLONG;
        report_error("manager temporary path");
        goto cleanup;
    }

    out_fd = open(temp_path, O_WRONLY | O_CREAT | O_TRUNC,
                  status.st_mode & 0777);
    if (out_fd < 0) {
        report_error(temp_path);
        goto cleanup;
    }

    if (write_all(out_fd, manager_patched_blob, manager_patched_blob_size) != 0) {
        report_error("write patched manager temporary file");
        goto cleanup;
    }
    if (close(out_fd) != 0) {
        out_fd = -1;
        report_error("close patched manager temporary file");
        goto cleanup;
    }
    out_fd = -1;

    if (rename(temp_path, MANAGER_PATH) != 0) {
        report_error("replace manager.app");
        remove(temp_path);
        goto cleanup;
    }

    free(current);
    current = (unsigned char *)malloc(manager_patched_blob_size);
    if (current == NULL) {
        report_error("malloc patched manager verification");
        goto cleanup;
    }

    fd = open(MANAGER_PATH, O_RDONLY);
    if (fd < 0) {
        report_error("reopen patched manager");
        goto cleanup;
    }
    if (fstat(fd, &status) != 0 ||
        status.st_size != (off_t)manager_patched_blob_size ||
        read_all(fd, current, manager_patched_blob_size) != 0) {
        errno = EIO;
        report_error("verify patched manager size/content");
        goto cleanup;
    }
    if (memcmp(current, manager_patched_blob, manager_patched_blob_size) != 0) {
        errno = EIO;
        report_error("verify patched manager bytes");
        goto cleanup;
    }

    result = 0;

cleanup:
    if (fd >= 0)
        close(fd);
    if (out_fd >= 0)
        close(out_fd);
    free(current);
    return result;
}

int patcher_backup_and_patch(void)
{
    last_error[0] = 0;
    last_error_number = 0;
    patcher_log("START backup_and_patch");
    if (mkdir(BACKUP_DIR, 0755) != 0 && errno != EEXIST) {
        patcher_log("FAIL mkdir %s errno=%d", BACKUP_DIR, errno);
        report_error(BACKUP_DIR);
        return -1;
    }

    patcher_log("BEGIN copy tree /mnt/diska -> %s", BACKUP_DISK);
    if (copy_directory("/mnt/diska", BACKUP_DISK) != 0) {
        report_fallback_error("copy tree /mnt/diska");
        patcher_log("FAIL copy tree errno=%d", last_error_number);
        printf("Full disk backup failed; partial backup retained\n");
        return -1;
    }

    patcher_log("DONE copy tree; copy manager backup");
    if (copy_file(MANAGER_PATH, BACKUP_MANAGER) != 0) {
        report_fallback_error("copy manager backup");
        patcher_log("FAIL manager backup errno=%d", last_error_number);
        printf("Separate manager backup failed; backup retained\n");
        return -1;
    }

    patcher_log("DONE manager backup; patch manager");
    if (patch_manager() != 0) {
        report_fallback_error("patch manager.app");
        patcher_log("FAIL patch_manager errno=%d", last_error_number);
        printf("Patch failed; original manager backup retained\n");
        return -1;
    }
    patcher_log("SUCCESS backup and patch completed");
    return 0;
}

static int backup_manager_is_valid(void)
{
    int fd;
    struct stat status;
    unsigned char *buffer;
    int valid = 0;

    fd = open(BACKUP_MANAGER, O_RDONLY);
    if (fd < 0)
        return 0;
    if (fstat(fd, &status) != 0 ||
        !S_ISREG(status.st_mode) ||
        status.st_size != (off_t)manager_original_blob_size) {
        close(fd);
        return 0;
    }

    buffer = (unsigned char *)malloc(manager_original_blob_size);
    if (buffer == NULL) {
        close(fd);
        return 0;
    }
    if (read_all(fd, buffer, manager_original_blob_size) == 0 &&
        memcmp(buffer, manager_original_blob, manager_original_blob_size) == 0)
        valid = 1;

    free(buffer);
    close(fd);
    return valid;
}

int patcher_restore(void)
{
    patcher_log("START restore");

    if (!backup_manager_is_valid()) {
        errno = EINVAL;
        report_error("manager.app.bak is incomplete or does not match stock manager");
        patcher_log("FAIL restore: invalid manager backup");
        return -1;
    }
    if (copy_file(BACKUP_MANAGER, MANAGER_PATH) != 0) {
        patcher_log("FAIL restore errno=%d", errno);
        return -1;
    }
    patcher_log("SUCCESS restore");
    return 0;
}

int patcher_delete_backup(void)
{
    return remove_tree(BACKUP_DIR);
}

int patcher_backup_exists(void)
{
    return backup_manager_is_valid();
}
