#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "rfx_platform.h"
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#include <io.h>
#include <direct.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static bool utf8_to_wide(const char *path, wchar_t *out, int cap)
{
    return path && *path && out && cap > 0 &&
           MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, out, cap) > 0;
}

bool rfx_mmap_open_ro(const char *path, rfx_mapped_file_t *out)
{
    if (!out) return false;
    *out = (rfx_mapped_file_t){ .fd = -1 };
    wchar_t wpath[PATH_MAX];
    if (!utf8_to_wide(path, wpath, PATH_MAX)) return false;
    HANDLE file = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 ||
        (uintmax_t)size.QuadPart > SIZE_MAX) {
        CloseHandle(file); return false;
    }
    HANDLE map = CreateFileMappingA(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!map) { CloseHandle(file); return false; }
    void *data = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
    if (!data) { CloseHandle(map); CloseHandle(file); return false; }
    *out = (rfx_mapped_file_t){ .data = data, .size = (size_t)size.QuadPart,
                                .fd = -1, .win_file = file, .win_map = map };
    return true;
}

void rfx_mmap_close(rfx_mapped_file_t *f)
{
    if (!f) return;
    if (f->data) UnmapViewOfFile(f->data);
    if (f->win_map) CloseHandle(f->win_map);
    if (f->win_file) CloseHandle(f->win_file);
    *f = (rfx_mapped_file_t){ .fd = -1 };
}

void rfx_mmap_release_cold_pages(const rfx_mapped_file_t *f) { (void)f; }
void rfx_mmap_prefetch(const void *addr, size_t len) { (void)addr; (void)len; }
void rfx_mmap_hint(const void *ptr, size_t len, bool need) { (void)ptr; (void)len; (void)need; }

static bool publish_file(const char *path, const uint8_t *buf, size_t len, bool new_file)
{
    if (!path || !*path || !buf || !len) return false;
    char tmp[4096];
    wchar_t wpath[PATH_MAX], wtmp[PATH_MAX];
    if (!utf8_to_wide(path, wpath, PATH_MAX)) return false;
    static atomic_uint counter;
    HANDLE file;
    for (;;) {
        unsigned value = atomic_fetch_add_explicit(&counter, 1U, memory_order_relaxed) + 1U;
        int n = snprintf(tmp, sizeof tmp, "%s.tmp.%lu.%u", path,
                         (unsigned long)GetCurrentProcessId(), value);
        if (n < 0 || (size_t)n >= sizeof tmp) return false;
        if (!utf8_to_wide(tmp, wtmp, PATH_MAX)) return false;
        file = CreateFileW(wtmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE) break;
        DWORD error = GetLastError();
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) return false;
    }
    size_t pos = 0;
    bool ok = true;
    while (pos < len) {
        DWORD count = len - pos > (size_t)UINT32_MAX ? UINT32_MAX : (DWORD)(len - pos);
        DWORD written = 0;
        if (!WriteFile(file, buf + pos, count, &written, NULL) || !written) { ok = false; break; }
        pos += written;
    }
    if (ok && !FlushFileBuffers(file)) ok = false;
    if (!CloseHandle(file)) ok = false;
    if (ok && !MoveFileExW(wtmp, wpath, new_file ? 0 : MOVEFILE_REPLACE_EXISTING)) ok = false;
    if (!ok) DeleteFileW(wtmp);
    return ok;
}

#else
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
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
    rfx_mmap_hint(p, size < 4096u ? size : 4096u, true);
    return true;
}

void rfx_mmap_close(rfx_mapped_file_t *f)
{
    if (!f) return;
    if (f->data && f->size) munmap((void *)f->data, f->size);
    if (f->fd >= 0) close(f->fd);
    *f = (rfx_mapped_file_t){ .fd = -1 };
}

void rfx_mmap_release_cold_pages(const rfx_mapped_file_t *f)
{
    if (f && f->data && f->size)
#if defined(__APPLE__)
        (void)posix_madvise((void *)f->data, f->size, POSIX_MADV_DONTNEED);
#else
        (void)madvise((void *)f->data, f->size, MADV_DONTNEED);
#endif
}

void rfx_mmap_prefetch(const void *addr, size_t len)
{
    if (!addr || !len) return;
    const uintptr_t mask = 4095;
    const uintptr_t start = (uintptr_t)addr;
    const uintptr_t page = start & ~mask;
    if (len > UINTPTR_MAX - start) return;
    const uintptr_t end = start + len;
    if (end > UINTPTR_MAX - mask) return;
    const uintptr_t span = ((end + mask) & ~mask) - page;
    if (span > SIZE_MAX) return;
#if defined(__APPLE__)
    (void)posix_madvise((void *)page, (size_t)span, POSIX_MADV_WILLNEED);
#else
    (void)madvise((void *)page, (size_t)span, MADV_WILLNEED);
#endif
}

void rfx_mmap_hint(const void *ptr, size_t len, bool need)
{
#if defined(__linux__)
    if (!ptr || !len) return;
    const uintptr_t mask = 4095;
    const uintptr_t start = (uintptr_t)ptr;
    const uintptr_t page = start & ~mask;
    if (len > UINTPTR_MAX - start) return;
    const uintptr_t end = start + len;
    if (end > UINTPTR_MAX - mask) return;
    const uintptr_t span = ((end + mask) & ~mask) - page;
    if (span > SIZE_MAX) return;
    (void)madvise((void *)page, (size_t)span, need ? MADV_WILLNEED : MADV_DONTNEED);
#else
    (void)ptr;
    (void)len;
    (void)need;
#endif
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
        int published;
#if defined(__linux__)
        published = new_file ? renameat2(AT_FDCWD, tmp, AT_FDCWD, path, RENAME_NOREPLACE) : rename(tmp, path);
#else
        if (new_file) {
            published = link(tmp, path);
            if (published == 0 && unlink(tmp) < 0) published = -1;
        } else published = rename(tmp, path);
#endif
        if (published < 0) ok = false;
    }
    if (ok && fsync(dfd) < 0) ok = false;
    if (!ok) unlink(tmp);
    if (close(dfd) < 0) ok = false;
    return ok;
}

#endif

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
#if defined(_WIN32)
    wchar_t wpath[PATH_MAX];
    if (!utf8_to_wide(path, wpath, PATH_MAX)) return false;
    HANDLE file = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    size_t pos = 0;
    bool ok = true;
    for (;;) {
        uint8_t extra;
        void *dst = pos < cap ? out_buf + pos : &extra;
        size_t remaining = pos < cap ? cap - pos : 1;
        DWORD count = remaining > (size_t)UINT32_MAX ? UINT32_MAX : (DWORD)remaining;
        DWORD n = 0;
        if (!ReadFile(file, dst, count, &n, NULL)) { ok = false; break; }
        if (!n) break;
        if (pos == cap) { ok = false; break; }
        pos += n;
    }
    if (!CloseHandle(file)) ok = false;
    if (ok) *out_len = pos;
    return ok;
#else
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
#endif
}
