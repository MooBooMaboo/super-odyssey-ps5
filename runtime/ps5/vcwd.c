// A working directory for the title. The PS5 refuses chdir to titles (EPERM), while the runtime keeps its data root as
// the cwd and opens "extracted/romfs.bin", "cache/...", saves and settings by relative path. Linked with --wrap of
// the path-taking libc calls (ps5/tools/build-odyssey.sh): chdir records the folder, and each relative path is joined
// to it before the real call. getcwd / opendir / access are the SDK's ps5_* versions (link-recipe.sh --defsym), wrapped
// under those names.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char g_cwd[1024] = "/app0";

// path, or path joined to the working directory when relative ("." alone: the directory itself)
static const char *abs_path(const char *path, char *buf, size_t n) {
    if (!path || path[0] == '/' || !path[0]) return path;
    while (path[0] == '.' && path[1] == '/') path += 2;
    if (!strcmp(path, ".")) return g_cwd;
    return (size_t)snprintf(buf, n, "%s/%s", g_cwd, path) < n ? buf : path;
}
#define ABS(p) char p##_buf[1100]; p = abs_path(p, p##_buf, sizeof p##_buf)

int __real_stat(const char *, struct stat *);
int __wrap_chdir(const char *path) {
    ABS(path);
    struct stat st;
    if (!path || __real_stat(path, &st)) return -1;
    if (!S_ISDIR(st.st_mode)) return errno = ENOTDIR, -1;
    snprintf(g_cwd, sizeof g_cwd, "%s", path);
    for (size_t n = strlen(g_cwd); n > 1 && g_cwd[n - 1] == '/'; n--) g_cwd[n - 1] = 0;
    return 0;
}

char *__wrap_ps5_getcwd(char *buffer, size_t size) {
    if (!buffer || strlen(g_cwd) >= size) return errno = ERANGE, NULL;
    return strcpy(buffer, g_cwd);
}

FILE *__real_fopen(const char *, const char *);
FILE *__wrap_fopen(const char *path, const char *mode) { ABS(path); return __real_fopen(path, mode); }

int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...) {
    int mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    ABS(path);
    return __real_open(path, flags, mode);
}

int __wrap_stat(const char *path, struct stat *st) { ABS(path); return __real_stat(path, st); }
int __real_lstat(const char *, struct stat *);
int __wrap_lstat(const char *path, struct stat *st) { ABS(path); return __real_lstat(path, st); }
int __real_mkdir(const char *, mode_t);
int __wrap_mkdir(const char *path, mode_t mode) { ABS(path); return __real_mkdir(path, mode); }
int __real_rename(const char *, const char *);
int __wrap_rename(const char *from, const char *to) { ABS(from); ABS(to); return __real_rename(from, to); }
int __real_remove(const char *);
int __wrap_remove(const char *path) { ABS(path); return __real_remove(path); }
int __real_unlink(const char *);
int __wrap_unlink(const char *path) { ABS(path); return __real_unlink(path); }
int __real_rmdir(const char *);
int __wrap_rmdir(const char *path) { ABS(path); return __real_rmdir(path); }
char *__real_realpath(const char *, char *);
char *__wrap_realpath(const char *path, char *out) { ABS(path); return __real_realpath(path, out); }
DIR *__real_ps5_opendir(const char *);
DIR *__wrap_ps5_opendir(const char *path) { ABS(path); return __real_ps5_opendir(path); }
int __real_ps5_access(const char *, int);
int __wrap_ps5_access(const char *path, int mode) { ABS(path); return __real_ps5_access(path, mode); }

// The startup check (runtime/platform/main_ps5.c, after rt_paths_init): a relative file lands in the data root.
int vcwd_self_test(void) {
    FILE *f = fopen(".vcwd_test", "wb");
    if (!f) return -1;
    fclose(f);
    char want[1100];
    snprintf(want, sizeof want, "%s/.vcwd_test", g_cwd);
    struct stat st;
    int ok = __real_stat(want, &st) == 0 && remove(".vcwd_test") == 0 && __real_stat(want, &st) != 0;
    return ok ? 0 : -2;
}
