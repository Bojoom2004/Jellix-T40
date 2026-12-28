#include "patcher_fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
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

static void report_error(const char *where)
{
    printf("%s: errno=%d\n", where, errno);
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

    if (close(input_fd) != 0)
        result = -1;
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

    while ((entry = readdir(directory)) != NULL) {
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
            printf("Unsupported file type: %s\n", source_path);
            errno = EINVAL;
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

static long find_bytes(const unsigned char *data, size_t data_size,
                      const unsigned char *pattern, size_t pattern_size)
{
    size_t index;

    if (pattern_size == 0 || data_size < pattern_size)
        return -1;

    for (index = 0; index <= data_size - pattern_size; ++index) {
        if (memcmp(data + index, pattern, pattern_size) == 0)
            return (long)index;
    }
    return -1;
}

static int patch_manager(void)
{
    int fd = -1;
    int result = -1;
    struct stat status;
    unsigned char *data = NULL;
    size_t file_size;
    size_t offset = 0;
    size_t old_size = sizeof(OLD_PATH);
    size_t new_size = sizeof(NEW_PATH);
    long found;

    fd = open(MANAGER_PATH, O_RDONLY);
    if (fd < 0) {
        report_error(MANAGER_PATH);
        return -1;
    }

    if (fstat(fd, &status) != 0 ||
        !S_ISREG(status.st_mode) ||
        status.st_size <= 0 ||
        (unsigned long)status.st_size > MAX_PATCH_SIZE) {
        errno = EFBIG;
        report_error("manager.app size/type");
        goto cleanup;
    }

    file_size = (size_t)status.st_size;
    data = (unsigned char *)malloc(file_size);
    if (data == NULL) {
        report_error("malloc manager.app");
        goto cleanup;
    }

    while (offset < file_size) {
        ssize_t count = read(fd, data + offset, file_size - offset);

        if (count < 0) {
            if (errno == EINTR)
                continue;
            report_error("read manager.app");
            goto cleanup;
        }
        if (count == 0) {
            errno = EIO;
            report_error("short read manager.app");
            goto cleanup;
        }
        offset += (size_t)count;
    }

    close(fd);
    fd = -1;

    found = find_bytes(data, file_size,
                       (const unsigned char *)OLD_PATH, old_size);
    if (found < 0) {
        printf("Target path not found in manager.app\n");
        errno = ENOENT;
        goto cleanup;
    }

    if (new_size > old_size) {
        errno = EOVERFLOW;
        report_error("replacement path");
        goto cleanup;
    }

    memset(data + found, 0, old_size);
    memcpy(data + found, NEW_PATH, new_size);

    fd = open(MANAGER_PATH, O_WRONLY | O_TRUNC);
    if (fd < 0) {
        report_error("open manager.app for patch");
        goto cleanup;
    }

    if (write_all(fd, data, file_size) != 0) {
        report_error("write patched manager.app");
        goto cleanup;
    }

    result = 0;

cleanup:
    if (fd >= 0)
        close(fd);
    free(data);
    return result;
}

int patcher_backup_and_patch(void)
{
    if (mkdir(BACKUP_DIR, 0755) != 0 && errno != EEXIST) {
        report_error(BACKUP_DIR);
        return -1;
    }

    if (copy_directory("/mnt/diska", BACKUP_DISK) != 0) {
        printf("Full disk backup failed; cleaning partial backup\n");
        remove_tree(BACKUP_DIR);
        return -1;
    }

    if (copy_file(MANAGER_PATH, BACKUP_MANAGER) != 0) {
        printf("Separate manager backup failed; backup retained\n");
        return -1;
    }

    if (patch_manager() != 0) {
        printf("Patch failed; original manager backup retained\n");
        return -1;
    }
    return 0;
}

int patcher_restore(void)
{
    struct stat status;

    if (stat(BACKUP_MANAGER, &status) != 0 ||
        !S_ISREG(status.st_mode)) {
        printf("manager.app backup missing\n");
        errno = ENOENT;
        return -1;
    }
    return copy_file(BACKUP_MANAGER, MANAGER_PATH);
}

int patcher_delete_backup(void)
{
    return remove_tree(BACKUP_DIR);
}

int patcher_backup_exists(void)
{
    struct stat status;

    if (stat(BACKUP_DIR, &status) == 0 && S_ISDIR(status.st_mode))
        return 1;
    return 0;
}
