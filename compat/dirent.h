/* ds4 shim: <dirent.h> for MSVC, implemented over FindFirstFile/FindNextFile.
 * Covers opendir/readdir/closedir + d_name/d_type as used by ds4. */
#ifndef DS4_FAKE_DIRENT_H
#define DS4_FAKE_DIRENT_H
#include <ds4_compat.h>
#include <stdlib.h>
#include <string.h>

#define DT_UNKNOWN 0
#define DT_DIR     4
#define DT_REG     8

struct dirent {
    long  d_ino;
    int   d_type;
    char  d_name[MAX_PATH];
};

typedef struct DIR {
    HANDLE           handle;
    WIN32_FIND_DATAA find;
    int              have_pending;
    struct dirent    entry;
} DIR;

static inline DIR *opendir(const char *name) {
    if (!name || !*name) return NULL;
    size_t len = strlen(name);
    char *pattern = (char *)malloc(len + 3);
    if (!pattern) return NULL;
    memcpy(pattern, name, len);
    /* FindFirstFile accepts '/' as a path separator, so append "/" + "*"
     * unless the path already ends in a separator (92 == backslash). */
    if (len && (name[len - 1] == '/' || name[len - 1] == (char)92)) {
        pattern[len] = '*';
        pattern[len + 1] = '\0';
    } else {
        pattern[len] = '/';
        pattern[len + 1] = '*';
        pattern[len + 2] = '\0';
    }

    DIR *d = (DIR *)calloc(1, sizeof(DIR));
    if (!d) { free(pattern); return NULL; }
    d->handle = FindFirstFileA(pattern, &d->find);
    free(pattern);
    if (d->handle == INVALID_HANDLE_VALUE) { free(d); return NULL; }
    d->have_pending = 1;
    return d;
}

static inline struct dirent *readdir(DIR *d) {
    if (!d) return NULL;
    if (!d->have_pending) {
        if (!FindNextFileA(d->handle, &d->find)) return NULL;
    }
    d->have_pending = 0;
    strncpy(d->entry.d_name, d->find.cFileName, MAX_PATH - 1);
    d->entry.d_name[MAX_PATH - 1] = '\0';
    d->entry.d_type =
        (d->find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? DT_DIR : DT_REG;
    d->entry.d_ino = 0;
    return &d->entry;
}

static inline int closedir(DIR *d) {
    if (!d) return -1;
    if (d->handle != INVALID_HANDLE_VALUE) FindClose(d->handle);
    free(d);
    return 0;
}
#endif
