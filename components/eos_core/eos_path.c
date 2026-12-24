/*
 * Working directory and virtual root.
 *
 * ESP-IDF only knows absolute paths below a mount point. These wrappers, enabled with the linker's
 * --wrap option, resolve relative paths and "..", and make "/" list the mounted file systems.
 * The approach comes from BreezyBox (MIT, Valentyn Danylchuk); the code is written for EspOS.
 */
#include "eos.h"
#include "eos_fs.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

FILE *__real_fopen(const char *path, const char *mode);
int __real_open(const char *path, int flags, ...);
int __real_stat(const char *path, struct stat *st);
int __real_mkdir(const char *path, mode_t mode);
int __real_rename(const char *from, const char *to);
int __real_remove(const char *path);
int __real_unlink(const char *path);
int __real_rmdir(const char *path);
DIR *__real_opendir(const char *path);
struct dirent *__real_readdir(DIR *dir);
int __real_closedir(DIR *dir);

static char s_cwd[EOS_PATH_MAX] = "/data";

const char *eos_path_cwd(void) { return s_cwd; }

char *eos_path_resolve(const char *path, char *out, size_t size)
{
    size_t len = 0;
    if (size < 2) return NULL;
    if (path[0] != '/') {
        len = strlcpy(out, s_cwd, size);
        if (len >= size) return NULL;
        if (len == 1) len = 0;      /* "/" */
    }
    while (*path) {
        size_t part = strcspn(path, "/");
        if (part == 2 && path[0] == '.' && path[1] == '.') {
            while (len > 0 && out[--len] != '/') { }
        } else if (part > 0 && !(part == 1 && path[0] == '.')) {
            if (len + 1 + part >= size) return NULL;
            out[len++] = '/';
            memcpy(out + len, path, part);
            len += part;
        }
        path += part;
        while (*path == '/') path++;
    }
    if (len == 0) out[len++] = '/';
    out[len] = '\0';
    return out;
}

#define RESOLVE(var, path, failure)                                   \
    char var[EOS_PATH_MAX];                                           \
    if (!eos_path_resolve(path, var, sizeof(var))) {                  \
        errno = ENAMETOOLONG;                                         \
        return failure;                                               \
    }

/* "/" and the mount points are directories that no file system can describe or modify */
static bool is_virtual_dir(const char *path)
{
    return strcmp(path, "/") == 0 || eos_fs_find_mount(path) >= 0;
}

FILE *__wrap_fopen(const char *path, const char *mode)
{
    RESOLVE(full, path, NULL);
    return __real_fopen(full, mode);
}

int __wrap_open(const char *path, int flags, ...)
{
    va_list args;
    va_start(args, flags);
    int mode = (flags & O_CREAT) ? va_arg(args, int) : 0;
    va_end(args);
    RESOLVE(full, path, -1);
    return __real_open(full, flags, mode);
}

int __wrap_stat(const char *path, struct stat *st)
{
    RESOLVE(full, path, -1);
    if (is_virtual_dir(full)) {
        memset(st, 0, sizeof(*st));
        st->st_mode = S_IFDIR | 0755;
        return 0;
    }
    return __real_stat(full, st);
}

int __wrap_mkdir(const char *path, mode_t mode)
{
    RESOLVE(full, path, -1);
    if (is_virtual_dir(full)) { errno = EEXIST; return -1; }
    return __real_mkdir(full, mode);
}

int __wrap_rename(const char *from, const char *to)
{
    RESOLVE(full_from, from, -1);
    RESOLVE(full_to, to, -1);
    if (is_virtual_dir(full_from) || is_virtual_dir(full_to)) { errno = EBUSY; return -1; }
    return __real_rename(full_from, full_to);
}

int __wrap_remove(const char *path)
{
    RESOLVE(full, path, -1);
    if (is_virtual_dir(full)) { errno = EBUSY; return -1; }
    return __real_remove(full);
}

int __wrap_unlink(const char *path)
{
    RESOLVE(full, path, -1);
    return __real_unlink(full);
}

int __wrap_rmdir(const char *path)
{
    RESOLVE(full, path, -1);
    if (is_virtual_dir(full)) { errno = EBUSY; return -1; }
    return __real_rmdir(full);
}

int __wrap_chdir(const char *path)
{
    RESOLVE(full, path, -1);
    struct stat st;
    if (__wrap_stat(full, &st) != 0) { errno = ENOENT; return -1; }
    if (!S_ISDIR(st.st_mode)) { errno = ENOTDIR; return -1; }
    strcpy(s_cwd, full);
    return 0;
}

char *__wrap_getcwd(char *buf, size_t size)
{
    if (!buf) return strdup(s_cwd);
    if (strlcpy(buf, s_cwd, size) >= size) { errno = ERANGE; return NULL; }
    return buf;
}

/* The only open listing of "/": its address tells it apart from the DIR of a file system */
typedef struct {
    DIR dir;
    size_t next;
    struct dirent entry;
} root_dir_t;

static root_dir_t *s_root;

DIR *__wrap_opendir(const char *path)
{
    RESOLVE(full, path, NULL);
    if (strcmp(full, "/") != 0) return __real_opendir(full);
    if (s_root) { errno = EMFILE; return NULL; }
    s_root = calloc(1, sizeof(*s_root));
    if (!s_root) { errno = ENOMEM; return NULL; }
    return &s_root->dir;
}

struct dirent *__wrap_readdir(DIR *dir)
{
    if (!s_root || dir != &s_root->dir) return __real_readdir(dir);
    const eos_mount_t *mounts;
    size_t count = eos_fs_mounts(&mounts);
    while (s_root->next < count) {
        const eos_mount_t *m = &mounts[s_root->next++];
        if (!m->mounted) continue;
        s_root->entry.d_type = DT_DIR;
        strlcpy(s_root->entry.d_name, m->path + 1, sizeof(s_root->entry.d_name));
        return &s_root->entry;
    }
    return NULL;
}

int __wrap_closedir(DIR *dir)
{
    if (!s_root || dir != &s_root->dir) return __real_closedir(dir);
    free(s_root);
    s_root = NULL;
    return 0;
}
