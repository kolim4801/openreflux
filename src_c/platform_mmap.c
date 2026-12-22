#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "rfx_platform.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

bool rfx_mmap_open_ro(const char *path, rfx_mapped_file_t *out)
{
    if (!out) return false;
    *out = (rfx_mapped_file_t){ .fd = -1 };
    if (!path) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size <= 0 || (uintmax_t)st.st_size > SIZE_MAX) {
        close(fd); return false;
    }
    size_t size = (size_t)st.st_size;
    void *p = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (p == MAP_FAILED) { close(fd); return false; }
    if ((uintptr_t)p % 4096 != 0) { munmap(p, size); close(fd); return false; }
    *out = (rfx_mapped_file_t){ .data = p, .size = size, .fd = fd };
    return true;
}

void rfx_mmap_close(rfx_mapped_file_t *f)
{
    if (!f) return;
    if (f->data && f->size) munmap((void *)f->data, f->size);
    if (f->fd >= 0) close(f->fd);
    *f = (rfx_mapped_file_t){ .fd = -1 };
}

static bool publish_file(const char *path, const uint8_t *buf, size_t len, bool new_file)
{
    if (!path || !*path || !buf || !len) return false;
    char tmp[PATH_MAX], dir[PATH_MAX];
    size_t n = strlen(path);
    if (n >= sizeof dir) return false;
    memcpy(dir, path, n + 1);
    char *slash = strrchr(dir, '/');
    if (!slash) strcpy(dir, ".");
    else if (slash == dir) slash[1] = '\0';
    else *slash = '\0';
    int dfd = open(dir, O_RDONLY | O_CLOEXEC | O_DIRECTORY);
    if (dfd < 0) return false;
    static atomic_uint counter;
    int fd;
    for (;;) {
        unsigned value = atomic_fetch_add_explicit(&counter, 1U, memory_order_relaxed) + 1U;
        int written = snprintf(tmp, sizeof tmp, "%s.tmp.%ld.%u", path, (long)getpid(), value);
        if (written < 0 || (size_t)written >= sizeof tmp) { close(dfd); return false; }
        fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd >= 0) break;
        if (errno != EEXIST) { close(dfd); return false; }
    }
    size_t pos = 0;
    bool ok = true;
    while (pos < len) {
        ssize_t written = write(fd, buf + pos, len - pos);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { ok = false; break; }
        pos += (size_t)written;
    }
    if (ok && fsync(fd) < 0) ok = false;
    if (close(fd) < 0) ok = false;
    if (ok) {
        int published = new_file ? renameat2(AT_FDCWD, tmp, AT_FDCWD, path, RENAME_NOREPLACE) : rename(tmp, path);
        if (published < 0) ok = false;
    }
    if (ok && fsync(dfd) < 0) ok = false;
    if (!ok) unlink(tmp);
    if (close(dfd) < 0) ok = false;
    return ok;
}

bool rfx_atomic_write_file(const char *path, const uint8_t *buf, size_t len)
{
    return publish_file(path, buf, len, false);
}

bool rfx_atomic_create_save(const char *path, const uint8_t *buf, size_t len)
{
    return len == RFX_SAVE_BYTES && publish_file(path, buf, len, true);
}

bool rfx_atomic_write_save(const char *path, const uint8_t *buf, size_t len)
{
    return len == RFX_SAVE_BYTES && rfx_atomic_write_file(path, buf, len);
}

bool rfx_load_save_blob(const char *path, uint8_t *out_buf, size_t cap, size_t *out_len)
{
    if (out_len) *out_len = 0;
    if (!path || !out_buf || !out_len) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    size_t pos = 0;
    bool ok = true;
    for (;;) {
        uint8_t extra;
        void *dst = pos < cap ? out_buf + pos : &extra;
        size_t count = pos < cap ? cap - pos : 1;
        if (count > (size_t)SSIZE_MAX) count = (size_t)SSIZE_MAX;
        ssize_t n = read(fd, dst, count);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { ok = false; break; }
        if (n == 0) break;
        if (pos == cap) { ok = false; break; }
        pos += (size_t)n;
    }
    if (close(fd) < 0) ok = false;
    if (ok) *out_len = pos;
    return ok;
}
