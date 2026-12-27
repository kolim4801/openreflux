#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "rfx_platform.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdalign.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#if defined(__APPLE__)
#include <mach/mach_time.h>
#include <sched.h>
#endif
#if defined(_WIN32)
#include <windows.h>
#include <bcrypt.h>
#include <io.h>
#include <direct.h>
#include <process.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
#define access _access
#ifndef F_OK
#define F_OK 0
#endif
#define getpid _getpid
#else
#include <fcntl.h>
#include <unistd.h>
#endif
#if defined(RFX_BACKEND_KMSDRM)
#include <spawn.h>
#include <sys/statvfs.h>
#include <sys/wait.h>

extern char **environ;
static const char vim_video_dir[] = "/mnt/games/saves/config";
static const char vim_video_path[] = "/mnt/games/saves/config/OpenReflux.video";
static const char vim_settings_path[] = "/mnt/games/saves/config/OpenReflux.cfg";
#endif

alignas(max_align_t) static uint8_t g_ada_arena[RFX_ARENA_BYTES];
static uint8_t g_save_blob[RFX_SAVE_BYTES];
static rfx_input_ctx_t g_input_ctx;
static rfx_mapped_file_t g_pak = { .fd = -1 };
static volatile sig_atomic_t g_stop;

extern void openreflux_init(void);
extern void openreflux_final(void);

static void stop_handler(int sig) { (void)sig; g_stop = 1; }
static double seconds(void)
{
#if defined(_WIN32)
    LARGE_INTEGER counter, frequency;
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&counter)) return 0;
    return (double)counter.QuadPart / (double)frequency.QuadPart;
#else
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return 0;
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
#endif
}
static bool number(const char *s, uint64_t *v)
{
    char *end;
    if (!*s || *s == '-' || *s == '+') return false;
    errno = 0;
    unsigned long long n = strtoull(s, &end, 0);
    if (errno || *end) return false;
    *v = (uint64_t)n;
    return true;
}
static uint64_t le(const uint8_t *p, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= (uint64_t)p[i] << (8 * i);
    return v;
}
/* The pack mount validates the table; repeat bounds checks before reading it. */
static bool soak_cue(unsigned round, rfx_video_cue_t *cue)
{
    if (g_pak.size < 64) return false;
    uint64_t off = le(g_pak.data + 32, 8), count = le(g_pak.data + 40, 4);
    if (off > g_pak.size || count > (g_pak.size - off) / 64) return false;
    bool bar_reel = false, victory_reel = false, soul_reel = false;
    for (uint64_t i = 0; i < count; ++i) {
        uint64_t reel = le(g_pak.data + off + i * 64, 4);
        bar_reel |= reel == RFX_BAR_MOTION_REEL;
        victory_reel |= reel == RFX_VICTORY_REEL;
        soul_reel |= reel == RFX_SOUL_REEL;
    }
    unsigned reels[] = {0, 2, 1, 0, 0, 0};
    unsigned span = 3;
    if (bar_reel) reels[span++] = RFX_BAR_MOTION_REEL;
    if (victory_reel) reels[span++] = RFX_VICTORY_REEL;
    if (soul_reel) reels[span++] = RFX_SOUL_REEL;
    unsigned reel = reels[round % span];
    uint64_t matches = 0;
    for (uint64_t i = 0; i < count; ++i)
        if (le(g_pak.data + off + i * 64, 4) == reel) ++matches;
    if (!matches) return false;
    uint64_t selected = (round / span) % matches;
    for (uint64_t i = 0; i < count; ++i) {
        const uint8_t *p = g_pak.data + off + i * 64;
        if (le(p, 4) != reel) continue;
        if (selected-- != 0) continue;
        *cue = (rfx_video_cue_t){ .reel_id = reel, .start_idr_pts = le(p + 8, 8),
            .outcome_idr_pts = le(p + 16, 8), .end_pts = le(p + 24, 8),
            .loop_clip = (uint8_t)le(p + 56, 4), .playback_rate_q4 = 16 };
        return true;
    }
    return false;
}
static long memory_field(const char *path, const char *key)
{
#if defined(__linux__)
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    char buf[8192]; ssize_t used = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (used <= 0) return -1;
    buf[used] = '\0';
    size_t n = strlen(key);
    for (char *p = buf; *p;) {
        if (!strncmp(p, key, n) && p[n] == ':') {
            char *end; errno = 0;
            long value = strtol(p + n + 1, &end, 10);
            return errno || end == p + n + 1 ? -1 : value;
        }
        char *end = strchr(p, '\n');
        if (!end) break;
        p = end + 1;
    }
    return -1;
#else
    (void)path;
    (void)key;
    return -1;
#endif
}
static struct {
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    char path[PATH_MAX];
    uint8_t blob[RFX_SAVE_BYTES];
    bool sync_init, running, pending, stop, failed, write_failed;
} g_save_writer;

static void *save_writer_main(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&g_save_writer.lock);
    for (;;) {
        while (!g_save_writer.pending && !g_save_writer.stop)
            pthread_cond_wait(&g_save_writer.cond, &g_save_writer.lock);
        if (g_save_writer.stop && !g_save_writer.pending) break;
        uint8_t blob[RFX_SAVE_BYTES]; char path[PATH_MAX];
        memcpy(blob, g_save_writer.blob, sizeof blob);
        memcpy(path, g_save_writer.path, sizeof path);
        g_save_writer.pending = false;
        pthread_mutex_unlock(&g_save_writer.lock);
        bool ok = rfx_atomic_write_save(path, blob, sizeof blob);
        pthread_mutex_lock(&g_save_writer.lock);
        if (!ok) {
            if (!g_save_writer.pending) memcpy(g_save_writer.blob, blob, sizeof blob);
            g_save_writer.failed = true;
            g_save_writer.write_failed = true;
            fprintf(stderr, "Autosave write failed: %s\n", path);
        } else {
            g_save_writer.failed = false;
        }
    }
    pthread_mutex_unlock(&g_save_writer.lock);
    return NULL;
}
static bool save_writer_start(const char *path)
{
    if (strlen(path) >= sizeof g_save_writer.path) return false;
    if (pthread_mutex_init(&g_save_writer.lock, NULL)) return false;
    if (pthread_cond_init(&g_save_writer.cond, NULL)) {
        pthread_mutex_destroy(&g_save_writer.lock); return false;
    }
    g_save_writer.sync_init = true;
    strcpy(g_save_writer.path, path);
    if (pthread_create(&g_save_writer.thread, NULL, save_writer_main, NULL)) return false;
    g_save_writer.running = true;
    return true;
}
static bool save_writer_submit(const uint8_t *blob, const char *path)
{
    if (!g_save_writer.running) return rfx_atomic_write_save(path, blob, RFX_SAVE_BYTES);
    pthread_mutex_lock(&g_save_writer.lock);
    memcpy(g_save_writer.blob, blob, RFX_SAVE_BYTES);
    g_save_writer.pending = true;
    pthread_cond_signal(&g_save_writer.cond);
    pthread_mutex_unlock(&g_save_writer.lock);
    return true;
}
static bool save_writer_failed(void)
{
    if (!g_save_writer.running) return false;
    pthread_mutex_lock(&g_save_writer.lock);
    bool failed = g_save_writer.write_failed;
    g_save_writer.write_failed = false;
    pthread_mutex_unlock(&g_save_writer.lock);
    return failed;
}
static bool save_writer_finish(void)
{
    if (g_save_writer.running) {
        pthread_mutex_lock(&g_save_writer.lock);
        g_save_writer.stop = true;
        pthread_cond_broadcast(&g_save_writer.cond);
        pthread_mutex_unlock(&g_save_writer.lock);
        pthread_join(g_save_writer.thread, NULL);
    }
    bool ok = !g_save_writer.failed;
    if (g_save_writer.sync_init) {
        pthread_cond_destroy(&g_save_writer.cond);
        pthread_mutex_destroy(&g_save_writer.lock);
    }
    memset(&g_save_writer, 0, sizeof g_save_writer);
    return ok;
}
#if defined(_WIN32)
static HANDLE g_pace_timer;
static void close_pace_timer(void)
{
    if (g_pace_timer) CloseHandle(g_pace_timer);
}
#endif
static void pace_frame(bool vsync, bool interactive, double *next, struct timespec *abs_next)
{
    if (vsync) return;
#if defined(_WIN32)
    (void)interactive;
    (void)abs_next;
    *next += 1.0 / 60.0;
    double now = seconds();
    if (*next < now - 1.0 / 60.0) *next = now;
    static bool timer_initialized;
    if (!timer_initialized) {
        timer_initialized = true;
        g_pace_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!g_pace_timer) g_pace_timer = CreateWaitableTimerW(NULL, TRUE, NULL);
        if (g_pace_timer) (void)atexit(close_pace_timer);
    }
    double remaining = *next - seconds();
    if (remaining > 0.0005 && g_pace_timer) {
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)((remaining - 0.0005) * 10000000.0);
        if (SetWaitableTimer(g_pace_timer, &due, 0, NULL, NULL, FALSE))
            (void)WaitForSingleObject(g_pace_timer, INFINITE);
    }
    while (*next - seconds() > 0 && !g_stop) {
        YieldProcessor();
        SwitchToThread();
    }
#else
    if (interactive) {
        abs_next->tv_nsec += 16666667L;
        if (abs_next->tv_nsec >= 1000000000L) { ++abs_next->tv_sec; abs_next->tv_nsec -= 1000000000L; }
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == 0 &&
            (double)(now.tv_sec - abs_next->tv_sec) + (now.tv_nsec - abs_next->tv_nsec) / 1e9 > 1.0 / 60.0)
            *abs_next = now;
#if defined(__APPLE__)
        if (clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
            double remaining = (double)(abs_next->tv_sec - now.tv_sec) +
                               (abs_next->tv_nsec - now.tv_nsec) / 1e9;
            if (remaining > 0) {
                mach_timebase_info_data_t timebase;
                if (mach_timebase_info(&timebase) == KERN_SUCCESS && timebase.denom != 0) {
                    const uint64_t now_ticks = mach_absolute_time();
                    const long double ns_per_tick = (long double)timebase.numer / timebase.denom;
                    const uint64_t wait_ticks = (uint64_t)((long double)remaining * 1000000000.0L / ns_per_tick);
                    const uint64_t target_ticks = now_ticks + wait_ticks;
                    if (remaining > 0.0005) {
                        const uint64_t sleep_target = now_ticks + (uint64_t)((long double)(remaining - 0.0005) * 1000000000.0L / ns_per_tick);
                        if (!g_stop) (void)mach_wait_until(sleep_target);
                    }
                    while (!g_stop && mach_absolute_time() < target_ticks) sched_yield();
                } else {
                    struct timespec delay = {(time_t)remaining, (long)((remaining - (time_t)remaining) * 1e9)};
                    while (nanosleep(&delay, &delay) && errno == EINTR && !g_stop) {}
                }
            }
        }
#else
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, abs_next, NULL) == EINTR && !g_stop) {}
#endif
    } else {
        *next += 1.0 / 60.0;
        double now = seconds();
        if (*next < now - 1.0 / 60.0) *next = now;
        double remaining = *next - now;
        if (remaining > 0) {
            struct timespec delay = {(time_t)remaining, (long)((remaining - (time_t)remaining) * 1e9)};
            while (nanosleep(&delay, &delay) && errno == EINTR && !g_stop) {}
        }
    }
#endif
}
static bool save_game(const char *path)
{
    return openreflux_ada_export_save(g_save_blob, sizeof g_save_blob) == RFX_OK &&
           rfx_atomic_write_save(path, g_save_blob, sizeof g_save_blob);
}
static bool load_legacy_resolution(const char *path, enum rfx_render_resolution *resolution)
{
    uint8_t bytes[2];
    size_t size;
    if (!path[0] || !rfx_load_save_blob(path, bytes, sizeof bytes, &size) || size != sizeof bytes ||
        bytes[0] < '0' || bytes[0] > '0' + RFX_RES_216P || bytes[1] != '\n') return false;
    *resolution = (enum rfx_render_resolution)(bytes[0] - '0');
    return true;
}

static void settings_paths(const char *save_path, char cfg[PATH_MAX], char legacy[PATH_MAX])
{
    int n = 0;
    if (save_path) {
        n = snprintf(legacy, PATH_MAX, "%s.video", save_path);
        if (n < 0 || n >= PATH_MAX) legacy[0] = 0;
#if defined(RFX_BACKEND_KMSDRM)
        struct stat st;
        if (!strcmp(save_path, "/run/saves/OpenReflux/openreflux.sav") &&
            stat(vim_video_dir, &st) == 0 && S_ISDIR(st.st_mode)) {
            memcpy(cfg, vim_settings_path, sizeof vim_settings_path);
            return;
        }
#endif
        n = snprintf(cfg, PATH_MAX, "%s.cfg", save_path);
    } else {
#if defined(_WIN32)
        const wchar_t *wbase = _wgetenv(L"APPDATA");
        char base_utf8[PATH_MAX];
        if (wbase && *wbase &&
            WideCharToMultiByte(CP_UTF8, 0, wbase, -1, base_utf8, sizeof base_utf8, NULL, NULL))
            n = snprintf(cfg, PATH_MAX, "%s\\OpenReflux\\settings.cfg", base_utf8);
#elif defined(__APPLE__)
        const char *base = getenv("HOME");
        if (base && *base) n = snprintf(cfg, PATH_MAX, "%s/Library/Application Support/OpenReflux/settings.cfg", base);
#else
        const char *base = getenv("XDG_CONFIG_HOME");
        if (base && *base) n = snprintf(cfg, PATH_MAX, "%s/openreflux/settings.cfg", base);
        else {
            base = getenv("HOME");
            if (base && *base) n = snprintf(cfg, PATH_MAX, "%s/.config/openreflux/settings.cfg", base);
        }
#endif
    }
    if (n < 0 || n >= PATH_MAX) cfg[0] = 0;
}

static char *trim_setting(char *s)
{
    s += strspn(s, " \t\r\n");
    size_t len = strlen(s);
    while (len && strchr(" \t\r\n", s[len - 1])) s[--len] = '\0';
    return s;
}

/* Returns true when settings were recovered from a legacy file. */
static bool load_settings(const char *path, const char *legacy, enum rfx_render_resolution *resolution,
                          rfx_host_settings_t *hs)
{
    hs->visual_shader_mode = 0;
    if (!path[0]) return false;
#if defined(_WIN32)
    wchar_t wpath[PATH_MAX];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, PATH_MAX)) return false;
    FILE *f = _wfopen(wpath, L"r");
#else
    FILE *f = fopen(path, "r");
#endif
    if (!f) {
        if (errno != ENOENT) return false;
#if defined(RFX_BACKEND_KMSDRM)
        if (!strcmp(path, vim_settings_path) && load_legacy_resolution(vim_video_path, resolution))
            return true;
#endif
        return load_legacy_resolution(legacy, resolution);
    }
    uint8_t res = (uint8_t)*resolution;
    const struct { const char *key; uint8_t *field, max; } fields[] = {
        {"resolution", &res, RFX_RES_216P},
        {"master_volume", &hs->master_volume, 100}, {"bgm_volume", &hs->bgm_volume, 100},
        {"sfx_volume", &hs->sfx_volume, 100}, {"voice_volume", &hs->voice_volume, 100},
        {"fullscreen", &hs->fullscreen, 1}, {"bloom", &hs->bloom_enabled, 1},
        {"rumble", &hs->rumble_enabled, 1}, {"show_fps", &hs->show_fps, 1},
        {"language", &hs->language_index, 15},
        {"room_reverb", &hs->room_reverb, 1},
    };
    char line[512];
    while (fgets(line, sizeof line, f)) {
        if (strlen(line) == sizeof line - 1 && !strchr(line, '\n')) {
            int ch;
            do { ch = fgetc(f); } while (ch != '\n' && ch != EOF);
            continue;
        }
        char *value = strchr(line, '=');
        if (!value) continue;
        *value++ = '\0';
        const char *key = trim_setting(line);
        value = trim_setting(value);
        if (*value < '0' || *value > '9') continue;
        char *end;
        unsigned long n = strtoul(value, &end, 10);
        if (*end) continue;
        if (!strcmp(key, "shader_mode")) {
            hs->visual_shader_mode = (uint8_t)(n > 4 ? 4 : n);
            continue;
        }
        for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
            if (strcmp(key, fields[i].key)) continue;
            if (n <= fields[i].max) *fields[i].field = (uint8_t)n;
            break;
        }
    }
    fclose(f);
    *resolution = (enum rfx_render_resolution)res;
    return false;
}

#if defined(RFX_BACKEND_KMSDRM)
static bool vim_video_mount(bool write_access)
{
    char *open_args[] = {"/usr/sbin/storage-mount", "saves_open_rw", "--no-format", NULL};
    char *close_args[] = {"/usr/sbin/storage-mount", "saves_close_rw", NULL};
    char **args = write_access ? open_args : close_args;
    pid_t pid, result;
    int status;
    if (posix_spawn(&pid, args[0], NULL, NULL, args, environ)) return false;
    do { result = waitpid(pid, &status, 0); } while (result < 0 && errno == EINTR);
    return result == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif

static int mkdir_settings_dir(const char *path)
{
#if defined(_WIN32)
    wchar_t wpath[PATH_MAX];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, PATH_MAX)) {
        errno = EINVAL;
        return -1;
    }
    return _wmkdir(wpath);
#else
    return mkdir(path, 0700);
#endif
}

static void make_settings_parent(char *path)
{
    char *slash = strrchr(path, '/');
#if defined(_WIN32)
    char *backslash = strrchr(path, '\\');
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    if (slash == path + 2 && path[1] == ':') return;
#endif
    if (!slash || slash == path) return;
    const char separator = *slash;
    *slash = '\0';
    if (mkdir_settings_dir(path) < 0 && errno == ENOENT) {
        make_settings_parent(path);
        (void)mkdir_settings_dir(path);
    }
    *slash = separator;
}

static bool store_settings(const char *path, enum rfx_render_resolution resolution,
                           const rfx_host_settings_t *hs)
{
    if (!path[0]) return true;
    char bytes[512];
    int n = snprintf(bytes, sizeof bytes,
        "resolution=%u\nmaster_volume=%u\nbgm_volume=%u\nsfx_volume=%u\nvoice_volume=%u\n"
        "fullscreen=%u\nbloom=%u\nrumble=%u\nshow_fps=%u\nlanguage=%u\nshader_mode=%u\nroom_reverb=%u\n",
        (unsigned)resolution, (unsigned)hs->master_volume, (unsigned)hs->bgm_volume,
        (unsigned)hs->sfx_volume, (unsigned)hs->voice_volume, (unsigned)hs->fullscreen,
        (unsigned)hs->bloom_enabled, (unsigned)hs->rumble_enabled, (unsigned)hs->show_fps,
        (unsigned)hs->language_index, (unsigned)(hs->visual_shader_mode > 4 ? 4 : hs->visual_shader_mode),
        (unsigned)(hs->room_reverb != 0));
    if (n < 0 || (size_t)n >= sizeof bytes) return false;
    uint8_t existing[sizeof bytes];
    size_t size;
    if (rfx_load_save_blob(path, existing, sizeof existing, &size) &&
        size == (size_t)n && !memcmp(existing, bytes, size)) return true;
#if defined(RFX_BACKEND_KMSDRM)
    struct statvfs fs;
    if (!strcmp(path, vim_settings_path) && statvfs(vim_video_dir, &fs) == 0 && (fs.f_flag & ST_RDONLY)) {
        if (!vim_video_mount(true)) return false;
        const bool saved = rfx_atomic_write_file(path, (const uint8_t *)bytes, (size_t)n);
        const bool closed = vim_video_mount(false);
        return saved && closed;
    }
#endif
    char parent[PATH_MAX];
    strcpy(parent, path);
    make_settings_parent(parent);
    return rfx_atomic_write_file(path, (const uint8_t *)bytes, (size_t)n);
}

static bool same_cue(const rfx_video_cue_t *a, const rfx_video_cue_t *b)
{
    return a->reel_id == b->reel_id && a->start_idr_pts == b->start_idr_pts &&
           a->outcome_idr_pts == b->outcome_idr_pts && a->end_pts == b->end_pts &&
           a->loop_clip == b->loop_clip;
}

static bool scene_blocks_turbo(const rfx_render_state_t *state, const rfx_hud_state_t *hud)
{
    return (hud->ui_flags & RFX_UI_OPENING_PLAYING) || state->active_video.reel_id == RFX_BAR_MOTION_REEL ||
           state->active_video.reel_id == RFX_VICTORY_REEL || state->active_video.reel_id == RFX_SOUL_REEL ||
           state->scene_mode == RFX_SCENE_PROLOGUE || state->scene_mode == RFX_SCENE_PAINTING;
}

static void drain_deferred_videos(rfx_video_ctx_t *video, const rfx_display_ctx_t *display,
                                  rfx_video_frame_t deferred[4], bool used[4], bool force)
{
    for (unsigned i = 0; i < 4; ++i) {
        if (used[i] && (force || !rfx_display_is_video_fd_busy(display, deferred[i].dmabuf_fd))) {
            rfx_video_release_frame(video, &deferred[i]);
            used[i] = false;
        }
    }
}

static void release_or_defer_video(rfx_render_ctx_t *renderer, rfx_video_ctx_t *video,
                                   const rfx_display_ctx_t *display, rfx_video_frame_t *held,
                                   bool *have_held, rfx_video_frame_t deferred[4], bool used[4])
{
    if (!*have_held) return;
    rfx_render_release_video(renderer);
    if (held->is_dmabuf && rfx_display_is_video_fd_busy(display, held->dmabuf_fd)) {
        drain_deferred_videos(video, display, deferred, used, false);
        unsigned slot = 4;
        bool duplicate = false;
        for (unsigned i = 0; i < 4; ++i) {
            if (used[i] && deferred[i].dmabuf_fd == held->dmabuf_fd) duplicate = true;
            if (!used[i] && slot == 4) slot = i;
        }
        if (!duplicate && slot < 4) { deferred[slot] = *held; used[slot] = true; }
        else if (!duplicate) fprintf(stderr, "Video deferred frame slots exhausted; retaining frame\n");
    } else {
        rfx_video_release_frame(video, held);
    }
    *held = (rfx_video_frame_t){ .dmabuf_fd = -1 };
    *have_held = false;
}

static bool effective_bloom_enabled(enum rfx_render_resolution res, const rfx_host_settings_t *hs)
{
#if defined(RFX_BACKEND_KMSDRM)
    static bool warned = false;
    if (hs->bloom_enabled && (res == RFX_RES_NATIVE || res == RFX_RES_720P)) {
        if (!warned) {
            warned = true;
            fprintf(stderr, "kmsdrm: disabling bloom at 720p/native to prevent Mali-G31 GPU timeout\n");
        }
        return false;
    }
#else
    (void)res;
#endif
    return hs->bloom_enabled != 0;
}

static void print_usage(FILE *stream, const char *program)
{
    fprintf(stream, "Usage: %s [--pak path] [--save path | --search-reference path] "
            "[--import-profile path | --import-search path] [--ruleset classic|extended] [--seed n] [--pvp-port port] "
            "[--headless] [--frames n] [--soak-99] [--show-fps] [--help]\n", program);
}

int main(int argc, char **argv)
{
    const char *pak_path = NULL, *save_path = NULL, *search_path = NULL, *import_path = NULL;
    bool imported = false;
    uint64_t seed = UINT64_C(0x4F524658), frames = 0, port = 8666;
    uint8_t ruleset = RFX_RULESET_EXTENDED;
    bool headless = false, soak = false, explicit_seed = false, cli_show_fps = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            print_usage(stdout, argv[0]);
            return 0;
        } else if (!strcmp(argv[i], "--headless")) headless = true;
        else if (!strcmp(argv[i], "--soak-99")) soak = true;
        else if (!strcmp(argv[i], "--show-fps")) cli_show_fps = true;
        else if ((!strcmp(argv[i], "--pak") || !strcmp(argv[i], "--save") ||
                  !strcmp(argv[i], "--search-reference") || !strcmp(argv[i], "--import-search") ||
                  !strcmp(argv[i], "--import-profile") || !strcmp(argv[i], "--ruleset") || !strcmp(argv[i], "--seed") ||
                  !strcmp(argv[i], "--pvp-port") || !strcmp(argv[i], "--frames")) && i + 1 < argc) {
            const char *opt = argv[i++], *arg = argv[i];
            if (!strcmp(opt, "--pak")) pak_path = arg;
            else if (!strcmp(opt, "--save")) save_path = arg;
            else if (!strcmp(opt, "--search-reference")) search_path = arg;
            else if (!strcmp(opt, "--import-search") || !strcmp(opt, "--import-profile")) {
                if (import_path) goto usage;
                import_path = arg;
            }
            else if (!strcmp(opt, "--ruleset")) {
                if (!strcmp(arg, "classic")) ruleset = RFX_RULESET_CLASSIC_101;
                else if (!strcmp(arg, "extended")) ruleset = RFX_RULESET_EXTENDED;
                else goto usage;
            } else if (!strcmp(opt, "--seed")) { if (!number(arg, &seed)) goto usage; explicit_seed = true; }
            else if (!strcmp(opt, "--frames")) { if (!number(arg, &frames) || !frames) goto usage; }
            else { if (!number(arg, &port) || !port || port > 65535) goto usage; }
        } else goto usage;
    }
    if (search_path && (!pak_path || save_path || soak || ruleset != RFX_RULESET_EXTENDED)) {
        fprintf(stderr, "--search-reference requires --pak and an isolated extended session\n"); return 1;
    }
    if (import_path && (!save_path || search_path || soak)) {
        fprintf(stderr, "Profile import requires a new --save and excludes preview and soak modes\n"); return 1;
    }
    if (import_path) {
#if defined(_WIN32)
        struct _stat st;
        if (_stat(save_path, &st) == 0 || errno != ENOENT) {
#else
        struct stat st;
        if (lstat(save_path, &st) == 0 || errno != ENOENT) {
#endif
            fprintf(stderr, "Profile import requires an unused save path: %s\n", save_path); return 1;
        }
    }
    if (soak && (!pak_path || (frames && frames < 99))) {
        fprintf(stderr, "--soak-99 requires --pak and at least 99 frames\n"); return 1;
    }
    if (!explicit_seed || !seed) {
        uint64_t random_seed = 0;
#if defined(_WIN32)
        if (BCryptGenRandom(NULL, (PUCHAR)&random_seed, sizeof random_seed,
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0 || !random_seed)
            random_seed = (uint64_t)GetTickCount64() ^ (uint64_t)_getpid();
#else
        int fd = open("/dev/urandom", O_RDONLY);
        ssize_t n = fd >= 0 ? read(fd, &random_seed, sizeof random_seed) : -1;
        if (fd >= 0) close(fd);
        if (n != (ssize_t)sizeof random_seed || !random_seed) {
            struct timespec t = {0};
            (void)clock_gettime(CLOCK_REALTIME, &t);
            random_seed = (uint64_t)t.tv_sec ^ ((uint64_t)t.tv_nsec << 32) ^ (uint64_t)getpid();
        }
#endif
        seed = random_seed ? random_seed : 1;
    }
#if defined(_WIN32)
    if (signal(SIGINT, stop_handler) == SIG_ERR || signal(SIGTERM, stop_handler) == SIG_ERR) return 1;
#else
    struct sigaction sa = {0}; sa.sa_handler = stop_handler; sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) || sigaction(SIGTERM, &sa, NULL)) return 1;
#endif
    int result = 1;
    bool ada = false, mapped = false, input_ok = false, audio_ok = false;
    bool can_save = false;
    bool display_ok = false, render_ok = false, video_ok = false;
    rfx_video_frame_t deferred_vfs[4] = { { .dmabuf_fd = -1 }, { .dmabuf_fd = -1 },
                                          { .dmabuf_fd = -1 }, { .dmabuf_fd = -1 } };
    bool deferred_used[4] = {0};
    rfx_video_frame_t held_vf = { .dmabuf_fd = -1 };
    bool have_held = false;
#if defined(RFX_HAVE_PVP_NET)
    bool net_ok = false;
    rfx_pvp_net_ctx_t *net = rfx_pvp_net_static_ctx();
#else
    (void)port;
#endif
    rfx_audio_ctx_t *audio = rfx_audio_static_ctx();
    rfx_display_ctx_t *display = rfx_display_static_ctx();
    rfx_render_ctx_t *renderer = rfx_render_static_ctx();
    rfx_video_ctx_t *video = rfx_video_static_ctx();
    char settings_path[PATH_MAX] = {0}, legacy_video_path[PATH_MAX] = {0};
    settings_paths(save_path, settings_path, legacy_video_path);
#if defined(RFX_BACKEND_KMSDRM)
    enum rfx_render_resolution resolution = RFX_RES_216P;
    rfx_host_settings_t host_settings = { .master_volume = 100, .bgm_volume = 100,
        .sfx_volume = 100, .voice_volume = 100, .rumble_enabled = 1, .bloom_enabled = 0 };
#else
    enum rfx_render_resolution resolution = RFX_RES_NATIVE;
    rfx_host_settings_t host_settings = { .master_volume = 100, .bgm_volume = 100,
        .sfx_volume = 100, .voice_volume = 100, .rumble_enabled = 1, .bloom_enabled = 1 };
#endif
    bool migrated = load_settings(settings_path, legacy_video_path, &resolution, &host_settings);
    const char *fs_env = getenv("OPENREFLUX_FULLSCREEN");
    if (fs_env && (!strcmp(fs_env, "1") || !strcmp(fs_env, "true"))) host_settings.fullscreen = 1;
    if (cli_show_fps) host_settings.show_fps = 1;
    if (migrated && !headless && !soak && !store_settings(settings_path, resolution, &host_settings))
        fprintf(stderr, "Cannot migrate settings: %s\n", settings_path);
    size_t save_len = 0;
    if (save_path && !import_path) {
        if (rfx_load_save_blob(save_path, g_save_blob, sizeof g_save_blob, &save_len)) {
            if (save_len != RFX_SAVE_BYTES) { fprintf(stderr, "Invalid save size\n"); goto done; }
        } else if (access(save_path, F_OK) == 0 || errno != ENOENT) {
            fprintf(stderr, "Cannot load save: %s\n", save_path); goto done;
        }
    }
    openreflux_init(); ada = true;
    if (openreflux_ada_init(g_ada_arena, sizeof g_ada_arena, ruleset, seed,
                            save_len ? g_save_blob : NULL, save_len) != RFX_OK) {
        fprintf(stderr, "Core initialization failed\n"); goto done;
    }
    if (openreflux_ada_set_render_resolution(resolution) != RFX_OK ||
        openreflux_ada_set_host_settings(&host_settings) != RFX_OK) goto done;
    time_t now = time(NULL);
    struct tm *tm_now = localtime(&now);
    if (tm_now) {
        uint32_t ymd = (uint32_t)(tm_now->tm_year + 1900) * 10000U +
            (uint32_t)(tm_now->tm_mon + 1) * 100U + (uint32_t)tm_now->tm_mday;
        (void)openreflux_ada_v2_action(RFX_V2_SET_DATE, 0, 0, ymd);
    }
    if (save_path && !soak && !save_writer_start(save_path)) {
        fprintf(stderr, "Cannot start save writer\n"); goto done;
    }
    can_save = true;
    if (pak_path) {
        if (!rfx_mmap_open_ro(pak_path, &g_pak)) { fprintf(stderr, "Cannot map pak\n"); goto done; }
        mapped = true;
        rfx_mmap_view_t view = {g_pak.data, g_pak.size};
        if (openreflux_ada_mount_pak(&view) != RFX_OK) { fprintf(stderr, "Cannot mount pak\n"); goto done; }
    }
    if (search_path || import_path) {
        uint8_t reference[304]; /* OPF1 plus at most three SRO offers. */
        size_t length;
        if (!rfx_load_save_blob(import_path ? import_path : search_path, reference, sizeof reference, &length)) {
            fprintf(stderr, "Cannot read profile or search reference\n");
            goto done;
        }
        const rfx_mmap_view_t view = {reference, length};
        const enum rfx_status status = import_path ? openreflux_ada_import_profile(&view) :
                                                     openreflux_ada_mount_search_reference(&view);
        if (status != RFX_OK) {
            fprintf(stderr, "Invalid transfer or missing search navigation pack\n");
            goto done;
        }
        if (import_path) {
            if (openreflux_ada_export_save(g_save_blob, sizeof g_save_blob) != RFX_OK ||
                !rfx_atomic_create_save(save_path, g_save_blob, sizeof g_save_blob)) {
                fprintf(stderr, "Cannot create imported save: %s\n", save_path);
                goto done;
            }
            imported = true;
        }
    }
    const char *failure = NULL;
    if (!(input_ok = rfx_input_init(&g_input_ctx, headless))) failure = "input init failed";
    else if (!(audio_ok = rfx_audio_init(audio, headless))) failure = "audio init failed";
    else if (!(display_ok = rfx_display_init(display, 1280, 720, headless))) failure = "display init failed";
    else if (!rfx_display_make_current(display)) failure = "display make_current failed";
    else if (!(render_ok = rfx_render_init(renderer, display))) failure = "render init failed";
    else if (mapped) {
        if (!(video_ok = rfx_video_init(video, &g_pak, headless))) failure = "video init failed";
        else {
            rfx_video_set_dmabuf_enabled(video, rfx_render_supports_dmabuf(renderer));
            if (!rfx_audio_mount_pak(audio, &g_pak)) failure = "audio mount failed";
            else if (!rfx_render_mount_pak(renderer, &g_pak)) failure = "render mount failed";
        }
    }
#if defined(RFX_HAVE_PVP_NET)
    if (!failure && !search_path && !import_path && !(net_ok = rfx_pvp_net_init(net, (uint16_t)port, headless))) failure = "pvp net init failed";
#endif
    if (failure) {
        fprintf(stderr, "%s\n", failure);
        goto done;
    }
    rfx_audio_set_volumes(audio, host_settings.master_volume, host_settings.bgm_volume,
                          host_settings.sfx_volume, host_settings.voice_volume);
    rfx_audio_set_enhanced(audio, host_settings.room_reverb != 0);
    if (!headless && host_settings.fullscreen) rfx_display_set_fullscreen(display, true);
    uint8_t active_lang = host_settings.language_index;
    if (mapped && active_lang) rfx_render_set_language(renderer, &g_pak, active_lang);
    if (mapped) rfx_mmap_release_cold_pages(&g_pak);
    /* Keep the legacy label referenced for -Wunused-label. */

    if (false) goto fail;
    {
        uint64_t count = 0, switches = 0; double sum = 0, min = 0, max = 0;
        double start = seconds(), next = start;
        const char *dump_env = getenv("OPENREFLUX_AUDIO_DUMP");
        const bool dump_audio = dump_env && *dump_env;
        const bool interactive = !headless && !soak && !frames && !dump_audio;
        const bool vsync = interactive && rfx_display_is_vsync_paced(display);
        const bool accum_sim = vsync;
        double sim_accum = 1.0 / 60.0, last_loop_time = start;
        struct timespec abs_next;
#if defined(_WIN32)
        abs_next = (struct timespec){0};
#else
        (void)clock_gettime(CLOCK_MONOTONIC, &abs_next);
#endif
        rfx_render_state_t state = {0}, prev_state = {0};
        bool have_prev_state = false; rfx_hud_state_t hud = {0};
        rfx_game_menu_state_t menu = {0}; rfx_search_offer_ui_t offer = {0};
        rfx_bar_soul_ui_t bar_soul = {0}; rfx_v2_state_t v2_state = {0};
        uint8_t player_hand = 0; bool have_sim = false;
        uint32_t pending_buttons = 0;
        float pending_yaw = 0.0f, pending_pitch = 0.0f;
        double render_time = 0.0, last_render_tick = start, last_input_time = start;
        long cma_total = memory_field("/proc/meminfo", "CmaTotal");
        long cma_start = memory_field("/proc/meminfo", "CmaFree");
        rfx_video_cue_t previous = {0}; uint8_t prev_turbo = 0;
        bool have_cue = false, have_snapshots = false, failed = false, was_paused = false;
        bool save_retry_pending = false;
        double save_retry_at = 0.0;
        rfx_hud_state_t initial_hud = {0};
        if (openreflux_ada_query_hud(&initial_hud, sizeof initial_hud) != RFX_OK) failed = true;
        uint8_t prev_phase = initial_hud.match_phase;
        uint8_t prev_scene = RFX_SCENE_TITLE, prev_search_offers = 0;
        uint32_t saved_revision = 0;
        if (save_path) {
            if (openreflux_ada_save_revision(&saved_revision) != RFX_OK) failed = true;
            else have_snapshots = true;
        }
        float fps_ema = 60.0f, frame_ms_ema = 16.67f;
        uint8_t prev_cutin_pulse = 0, mute_restore_vol = 100;
        int16_t prev_player_intox = 0;
        double boot_end_sec = (!headless && !soak && mapped && rfx_render_has_ui_extras(renderer)) ? (start + 3.0) : 0.0;
        bool boot_active = boot_end_sec > 0.0;
        while (!failed && !g_stop && (!frames || count < frames) && (!soak || count < 99)) {
            rfx_input_frame_t input = {0};
            rfx_pointer_event_t pointer = {0};
            bool quit = false; rfx_input_poll(&g_input_ctx, &input, &pointer, &quit);
            uint32_t hotkeys = rfx_input_take_hotkeys(&g_input_ctx);
            if (hotkeys & RFX_HOTKEY_FULLSCREEN) {
                host_settings.fullscreen = !host_settings.fullscreen;
                rfx_display_set_fullscreen(display, host_settings.fullscreen != 0);
            }
            if (hotkeys & RFX_HOTKEY_FPS) host_settings.show_fps = !host_settings.show_fps;
            if (hotkeys & RFX_HOTKEY_MUTE) {
                if (host_settings.master_volume) {
                    mute_restore_vol = host_settings.master_volume;
                    host_settings.master_volume = 0;
                } else host_settings.master_volume = mute_restore_vol ? mute_restore_vol : 100;
                rfx_audio_set_volumes(audio, host_settings.master_volume, host_settings.bgm_volume,
                                      host_settings.sfx_volume, host_settings.voice_volume);
            }
            if (hotkeys) {
                (void)openreflux_ada_set_host_settings(&host_settings);
                if (!headless && !soak && !store_settings(settings_path, resolution, &host_settings))
                    fprintf(stderr, "Cannot save settings: %s\n", settings_path);
            }
            if (quit) break;

            if (boot_active) {
                double rem = boot_end_sec - seconds();
                uint8_t alpha;
                bool skip = (input.buttons_pressed & (RFX_BTN_CONFIRM | RFX_BTN_CANCEL | RFX_BTN_INTERACT)) || pointer.activate;
                if (skip || rem <= 0.0) { boot_active = false; alpha = 0; }
                else alpha = rem < 0.4 ? (uint8_t)(rem * 255.0 / 0.4) : 255u;
                input = (rfx_input_frame_t){0};
                pending_yaw = pending_pitch = 0.0f;
                pointer = (rfx_pointer_event_t){0};
                rfx_render_set_boot_notice(renderer, alpha);
                if (alpha > 0) {
                    const rfx_render_state_t boot_state = {0};
                    rfx_render_frame(renderer, &boot_state, NULL, NULL, 0, 0, NULL, 0.0f);
                    if (!rfx_display_present(display, NULL)) { failed = true; break; }
                    double now = seconds();
                    last_input_time = now; last_render_tick = now;
                    ++count; pace_frame(vsync, interactive, &next, &abs_next);
                    last_loop_time = seconds();
                    continue;
                }
                last_input_time = last_render_tick = seconds();
            }
            pending_yaw += input.look_yaw_delta;
            pending_pitch += input.look_pitch_delta;
            const bool prep = !soak && menu.menu_page == RFX_MENU_CLOSED &&
                state.scene_mode == RFX_SCENE_TABLETOP && hud.match_phase == RFX_PHASE_PREP_CARDS;
            if (pointer.present && !soak) {
                rfx_menu_hit_t hit = {RFX_POINTER_NO_ROW, RFX_POINTER_FOCUS};
                const bool captured = rfx_render_menu_pointer(renderer, pointer.x, pointer.y, &hit);
                if (prep && captured) rfx_render_prep_clear_focus(renderer);
                if (hit.action != RFX_POINTER_FOCUS)
                    (void)openreflux_ada_menu_pointer(hit.row, pointer.activate ? hit.action : RFX_POINTER_FOCUS);
                else if (!captured) {
                    const bool duel = menu.menu_page == RFX_MENU_CLOSED && state.scene_mode == RFX_SCENE_TABLETOP &&
                        (hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE || hud.match_phase == RFX_PHASE_GLASS_PICK);
                    bool handled = false;
                    if (prep) handled = rfx_render_prep_pointer(renderer, pointer.x, pointer.y,
                                                               pointer.activate, &input.buttons_pressed);
                    else if (duel) {
                        const bool lock_slot = (pending_buttons & RFX_BTN_CONFIRM) != 0 && !pointer.activate;
                        handled = rfx_render_duel_pointer(renderer, pointer.x, pointer.y, pointer.activate,
                                                          lock_slot ? NULL : &input.cursor_slot, &input.buttons_pressed);
                        if (handled && !lock_slot) g_input_ctx.cursor_slot = input.cursor_slot;
                    }
                    if (pointer.activate && !handled && !duel) input.buttons_pressed |= RFX_BTN_CONFIRM;
                }
            }
            if (prep && ((input.buttons_pressed & RFX_BTN_CANCEL) != 0 || input.move_x > 0.5f))
                rfx_render_prep_clear_focus(renderer);
            else if (prep && hud.hand_count > 0 && (input.move_y < -0.5f || input.move_y > 0.5f || input.move_x < -0.5f)) {
                rfx_render_prep_focus_card(renderer, hud.ui_cursor < hud.hand_count ? hud.ui_cursor : 0u);
            }
            if (soak) {
                input.buttons_pressed = (count & 1) ? RFX_BTN_CONFIRM : 0U;
                input.cursor_slot = (uint8_t)(count % RFX_MAX_TRAY_SLOTS);
            }
#if defined(RFX_HAVE_PVP_NET)
            rfx_pvp_cmd_t cmd;
            while (net_ok && rfx_pvp_net_poll(net, &cmd))
                if (openreflux_ada_apply_pvp_cmd(&cmd) != RFX_OK) fprintf(stderr, "PvP command rejected\n");
#endif
            double loop_now = seconds();
            if (accum_sim) {
                double frame_dt = fmin(fmax(loop_now - last_loop_time, 0.0), 0.05);
                if (fabs(frame_dt - 1.0 / 60.0) < 0.0005) frame_dt = 1.0 / 60.0;
                sim_accum += frame_dt;
                last_loop_time = loop_now;
            }
            pending_buttons |= input.buttons_pressed;
            uint16_t frame_sfx_mask = 0, frame_prologue_sounds = 0;
            uint8_t frame_reaction_id = 0, frame_offer_sound_events = 0;
            bool ran_sim_tick = false, quit_sim = false;
            unsigned ticks = 0;
            while ((!accum_sim && ticks == 0) ||
                   (accum_sim && ticks < 4 && (sim_accum >= 1.0 / 60.0 || !have_sim))) {
                if (accum_sim) sim_accum = fmax(0.0, sim_accum - 1.0 / 60.0);
                input.buttons_pressed = pending_buttons;
                pending_buttons = 0;
                if (v2_state.run_kind == 1 && menu.menu_page == RFX_MENU_CLOSED &&
                    state.scene_mode == RFX_SCENE_TABLETOP) {
                    if (input.buttons_pressed & RFX_BTN_VIEW_HAND)
                        (void)openreflux_ada_v2_action(RFX_V2_RESET_PUZZLE, 0, 0, 0);
                    if (input.buttons_pressed & RFX_BTN_ODDS_HUD)
                        (void)openreflux_ada_v2_action(RFX_V2_TOGGLE_HINT, 0, 0, 0);
                    input.buttons_pressed &= ~(RFX_BTN_VIEW_HAND | RFX_BTN_ODDS_HUD);
                }
                input.look_yaw_delta = pending_yaw;
                input.look_pitch_delta = pending_pitch;
                pending_yaw = pending_pitch = 0.0f;
                double input_time = seconds();
                float bar_walk_seconds = !accum_sim && !soak && !was_paused &&
                    (prev_scene == RFX_SCENE_BAR3D || prev_scene == RFX_SCENE_PROLOGUE_WALK)
                    ? (float)fmin(fmax(input_time - last_input_time, 0.0), 0.1)
                    : 1.0f / 60.0f;
                last_input_time = input_time;
                if (have_sim) { prev_state = state; have_prev_state = true; }
                if (openreflux_ada_tick_frame(&input, &state, bar_walk_seconds) != RFX_OK ||
                    openreflux_ada_query_hud(&hud, sizeof hud) != RFX_OK ||
                    openreflux_ada_query_menu(&menu) != RFX_OK ||
                    openreflux_ada_query_player_hand(&player_hand) != RFX_OK) { failed = true; break; }
                if (hud.ui_flags & RFX_UI_QUIT_REQUESTED) { quit_sim = true; break; }
                rfx_host_settings_t cur_hs = {0};
                if (openreflux_ada_query_host_settings(&cur_hs) != RFX_OK) { failed = true; break; }
                if (menu.render_resolution != resolution || memcmp(&cur_hs, &host_settings, 11) != 0) {
                    resolution = menu.render_resolution;
                    rfx_audio_set_volumes(audio, cur_hs.master_volume, cur_hs.bgm_volume,
                                          cur_hs.sfx_volume, cur_hs.voice_volume);
                    rfx_audio_set_enhanced(audio, cur_hs.room_reverb != 0);
                    if (cur_hs.fullscreen != host_settings.fullscreen)
                        rfx_display_set_fullscreen(display, cur_hs.fullscreen != 0);
                    host_settings = cur_hs;
                    if (!headless && !soak && !store_settings(settings_path, resolution, &host_settings))
                        fprintf(stderr, "Cannot save settings: %s\n", settings_path);
                }
                if (scene_blocks_turbo(&state, &hud)) {
                    input.turbo_hold = 0;
                    state.active_video.playback_rate_q4 = 16;
                }
                if (soak && !soak_cue((unsigned)count, &state.active_video)) { failed = true; break; }
    
                if (openreflux_ada_query_search_offer(&offer) != RFX_OK ||
                    openreflux_ada_query_bar_soul(&bar_soul) != RFX_OK ||
                    openreflux_ada_query_v2(&v2_state) != RFX_OK) { failed = true; break; }
                if (save_path && have_snapshots) {
                    uint32_t cur_rev;
                    if (openreflux_ada_save_revision(&cur_rev) != RFX_OK) { failed = true; break; }
                    bool left_result = prev_phase == RFX_PHASE_MATCH_OVER && prev_scene == RFX_SCENE_TABLETOP &&
                        (state.scene_mode == RFX_SCENE_BAR3D || state.scene_mode == RFX_SCENE_RESTROOM3D ||
                         state.scene_mode == RFX_SCENE_ROOM3D);
                    const bool bought_offer = offer.enabled && prev_scene == RFX_SCENE_BAR3D &&
                        state.scene_mode == RFX_SCENE_BAR3D && (prev_search_offers & ~offer.available);
                    const bool left_painting = prev_scene == RFX_SCENE_PAINTING && state.scene_mode != RFX_SCENE_PAINTING;
                    if (save_writer_failed()) {
                        save_retry_pending = true;
                        save_retry_at = loop_now + 1.0;
                    }
                    bool retry_due = save_retry_pending && loop_now >= save_retry_at;
                    if (cur_rev != saved_revision || left_result || bought_offer || left_painting ||
                        (prev_phase != RFX_PHASE_MATCH_OVER && hud.match_phase == RFX_PHASE_MATCH_OVER) || retry_due) {
                        if (openreflux_ada_export_save(g_save_blob, sizeof g_save_blob) != RFX_OK) { failed = true; break; }
                        if (!save_writer_submit(g_save_blob, save_path)) { failed = true; break; }
                        save_retry_pending = false;
                        saved_revision = cur_rev;
                    }
                }
                const bool paused = menu.menu_page != RFX_MENU_CLOSED;
                rfx_video_set_paused(video, paused);
                const bool first_win_summary = menu.menu_page == RFX_MENU_PROGRESS &&
                    state.scene_mode == RFX_SCENE_BAR3D && state.scene_blackout == 255;
                rfx_audio_set_paused(audio, paused && !first_win_summary, hud.audio_stem_id);
                if (scene_blocks_turbo(&state, &hud)) state.active_video.playback_rate_q4 = 16;
                if (was_paused && !paused) {
                    rfx_video_set_rate(video, input.turbo_hold != 0);
                    prev_turbo = input.turbo_hold;
                }
                was_paused = paused;
                if (!paused && video_ok && state.active_video.end_pts > state.active_video.start_idr_pts &&
                    (!have_cue || !same_cue(&previous, &state.active_video) || prev_turbo != input.turbo_hold || soak)) {
                    if (have_held && !(interactive && !soak && state.active_video.reel_id != RFX_BAR_MOTION_REEL && state.active_video.reel_id != RFX_SOUL_REEL)) {
                        release_or_defer_video(renderer, video, display, &held_vf, &have_held, deferred_vfs, deferred_used);
                    }
                    double ms = 0;
                    if (!rfx_video_apply_cue(video, &state.active_video, input.turbo_hold, &ms)) {
                        fprintf(stderr, "Video cue failed: reel=%" PRIu32 " pts=%" PRIu64 "\n", state.active_video.reel_id, state.active_video.start_idr_pts);
                        failed = true; break;
                    }
                    previous = state.active_video; prev_turbo = input.turbo_hold; have_cue = true;
                    if (!switches || ms < min) min = ms;
                    if (ms > max) max = ms;
                    sum += ms; ++switches;
                }
                frame_sfx_mask |= hud.sfx_event_mask;
                if (hud.reaction_voice_id) frame_reaction_id = hud.reaction_voice_id;
                frame_prologue_sounds |= state.prologue_sounds;
                frame_offer_sound_events |= offer.sound_events;
                ran_sim_tick = have_sim = true;
                ++ticks;
                prev_phase = hud.match_phase;
                prev_scene = state.scene_mode;
                prev_search_offers = offer.available;
            }
            if (failed || quit_sim) break;
            hud.sfx_event_mask = frame_sfx_mask;
            hud.reaction_voice_id = frame_reaction_id;
            state.prologue_sounds = frame_prologue_sounds;
            offer.sound_events = frame_offer_sound_events;
            const bool paused = menu.menu_page != RFX_MENU_CLOSED;
            const bool first_win_summary = menu.menu_page == RFX_MENU_PROGRESS &&
                state.scene_mode == RFX_SCENE_BAR3D && state.scene_blackout == 255;
            rfx_video_frame_t vf = { .dmabuf_fd = -1 };
            const bool prologue_room = !soak && (state.scene_mode == RFX_SCENE_PROLOGUE_WALK ||
                (state.scene_mode == RFX_SCENE_PROLOGUE &&
                 state.active_video.end_pts <= state.active_video.start_idr_pts));
            if (prologue_room && have_held) {
                release_or_defer_video(renderer, video, display, &held_vf, &have_held, deferred_vfs, deferred_used);
                have_cue = false;
            }
            if (!paused && video_ok && !prologue_room && rfx_video_acquire_frame_ex(video, &vf, !(interactive && have_held && !soak))) {
                if (have_held) {
                    release_or_defer_video(renderer, video, display, &held_vf, &have_held, deferred_vfs, deferred_used);
                }
                held_vf = vf; have_held = true;
            }
            const double render_tick = seconds();
            const double dt = render_tick - last_render_tick;
            if (dt > 0.0005 && dt < 1.0) {
                float ms = (float)(dt * 1000.0);
                frame_ms_ema += (ms - frame_ms_ema) * 0.1f;
                fps_ema = frame_ms_ema > 0.01f ? 1000.0f / frame_ms_ema : 60.0f;
            }
            if (!paused) render_time += dt;

            last_render_tick = render_tick;
            uint8_t subtitle = rfx_audio_reaction_active(audio, hud.reaction_voice_id);
            rfx_render_set_search_offer(renderer, offer);
            rfx_render_set_bar_soul(renderer, bar_soul);
            rfx_render_set_v2(renderer, v2_state);
            if (ran_sim_tick && offer.sound_events) rfx_audio_soul_events(audio, offer.sound_events);
            rfx_ending_scene_t ending = {0};
            (void)openreflux_ada_query_ending_scene(&ending);
            rfx_render_set_ending_scene(renderer, ending);
            rfx_ui_extra_state_t ui_extra = {0};
            (void)openreflux_ada_query_ui_extra(&ui_extra);
            if (ran_sim_tick && host_settings.rumble_enabled && !headless && !soak) {
                uint16_t sfx = hud.sfx_event_mask;
                if ((sfx & RFX_SFX_LOSS) || state.player_intox - prev_player_intox >= 25)
                    rfx_input_rumble(&g_input_ctx, 0xE000, 0x4000, 260);
                else if (sfx & RFX_SFX_RULE) rfx_input_rumble(&g_input_ctx, 0xC000, 0x5000, 220);
                else if (sfx & (RFX_SFX_WIN | RFX_SFX_FIRST_WIN)) rfx_input_rumble(&g_input_ctx, 0x8000, 0xA000, 180);
                else if (sfx & RFX_SFX_DRINK) rfx_input_rumble(&g_input_ctx, 0x7000, 0x3000, 140);
                else if ((sfx & RFX_SFX_CARD) || ui_extra.cutin_sfx_pulse != prev_cutin_pulse)
                    rfx_input_rumble(&g_input_ctx, 0x6000, 0xB000, 110);
                else if (sfx & (RFX_SFX_CHEERS | RFX_SFX_GLASS | RFX_SFX_PLAYER_GLASS))
                    rfx_input_rumble(&g_input_ctx, 0x2000, 0x9000, 80);
            }
            if (ran_sim_tick) {
                prev_cutin_pulse = ui_extra.cutin_sfx_pulse;
                prev_player_intox = state.player_intox;
            }
            rfx_render_set_ui_extra(renderer, ui_extra);

            if (mapped && ui_extra.language_index != active_lang) {
                rfx_render_set_language(renderer, &g_pak, ui_extra.language_index);
                active_lang = ui_extra.language_index;
            }
            rfx_audio_battle_banter(audio, &state, &hud, &menu, &ui_extra, paused, dt);
            rfx_render_set_banter_line(renderer, rfx_audio_banter_active(audio));
            rfx_render_set_music_time(renderer, rfx_audio_music_time_sec(audio));
            rfx_render_set_host_options(renderer, effective_bloom_enabled(resolution, &host_settings),
                                        host_settings.show_fps != 0, fps_ema, frame_ms_ema,
                                        video_ok ? rfx_video_backend_name(video) : "NONE");
            rfx_render_state_t render_state = state;
            if (accum_sim && (rfx_display_refresh_hz(display) > 60.5f || ticks == 0) && have_prev_state && !paused &&
                prev_state.scene_mode == state.scene_mode &&
                (state.scene_mode == RFX_SCENE_BAR3D || state.scene_mode == RFX_SCENE_RESTROOM3D ||
                 state.scene_mode == RFX_SCENE_ROOM3D || state.scene_mode == RFX_SCENE_PROLOGUE_WALK)) {
                float dx = state.cam_pos[0] - prev_state.cam_pos[0];
                float dy = state.cam_pos[1] - prev_state.cam_pos[1];
                float dz = state.cam_pos[2] - prev_state.cam_pos[2];
                if (dx * dx + dy * dy + dz * dz < 4.0f) {
                    const float pi = 3.14159265358979323846f;
                    float alpha = (float)fmin(fmax(sim_accum * 60.0, 0.0), 1.0);
                    float yaw_delta = fmodf(state.cam_yaw_rad - prev_state.cam_yaw_rad, 2.0f * pi);
                    if (yaw_delta > pi) yaw_delta -= 2.0f * pi;
                    if (yaw_delta < -pi) yaw_delta += 2.0f * pi;
                    for (int i = 0; i < 3; ++i)
                        render_state.cam_pos[i] = prev_state.cam_pos[i] + alpha * (state.cam_pos[i] - prev_state.cam_pos[i]);
                    render_state.cam_yaw_rad = prev_state.cam_yaw_rad + alpha * yaw_delta;
                    render_state.cam_pitch_rad = prev_state.cam_pitch_rad + alpha * (state.cam_pitch_rad - prev_state.cam_pitch_rad);
                    render_state.drunk_shader_pct = prev_state.drunk_shader_pct + alpha * (state.drunk_shader_pct - prev_state.drunk_shader_pct);
                    render_state.rim_glow_warn = (uint8_t)lrintf(prev_state.rim_glow_warn + alpha *
                        ((float)state.rim_glow_warn - prev_state.rim_glow_warn));
                    if (abs((int)state.scene_blackout - (int)prev_state.scene_blackout) < 200) {
                        const float blackout = prev_state.scene_blackout + alpha *
                            ((float)state.scene_blackout - prev_state.scene_blackout);
                        render_state.scene_blackout = (uint8_t)lrintf(fminf(fmaxf(blackout, 0.0f), 255.0f));
                    }
                }
            }
            rfx_render_frame(renderer, &render_state, &hud, &menu, player_hand, subtitle,
                             have_held ? &held_vf : NULL, (float)render_time);
            if (video_ok && !rfx_render_supports_dmabuf(renderer)) rfx_video_set_dmabuf_enabled(video, false);
            bool presented = rfx_display_present(display,
                !boot_active && have_held && state.active_video.reel_id != RFX_BAR_MOTION_REEL &&
                state.active_video.reel_id != RFX_SOUL_REEL &&
                !(ending.active && (ending.panel_id != 0 || (ending.flags & 0x1Cu) != 0))
                    ? &held_vf : NULL);
            if (video_ok) drain_deferred_videos(video, display, deferred_vfs, deferred_used, false);
            if (!presented) { failed = true; break; }
            const bool suppress_audio = paused && !first_win_summary;
            uint8_t bar_dialogue = !suppress_audio && state.scene_mode == RFX_SCENE_BAR3D &&
                (hud.ui_flags & RFX_UI_BAR_DIALOGUE) ? hud.ui_cursor : 0;
            rfx_render_state_t audio_state = state;
            if (suppress_audio) audio_state.prologue_sounds = 0;
            if (ran_sim_tick) {
                uint8_t audio_turbo = scene_blocks_turbo(&state, &hud) ? 0 : input.turbo_hold;
                rfx_audio_set_pan_slot(audio, hud.cursor_slot);
                for (unsigned ai = 0; ai < ticks; ++ai) {
                    if (ai > 0) audio_state.prologue_sounds = 0;
                    rfx_audio_update(audio, &audio_state, hud.audio_stem_id,
                                     suppress_audio || ai > 0 ? 0 : hud.sfx_event_mask,
                                     suppress_audio || ai > 0 ? 0 : hud.reaction_voice_id,
                                     bar_dialogue, audio_turbo);
                }
                if (!suppress_audio) {
                    rfx_audio_ending_scene(audio, &ending);
                    rfx_audio_ui_extra(audio, &ui_extra);
                }
            }
#if defined(RFX_HAVE_PVP_NET)
            if (net_ok) rfx_pvp_net_broadcast_state(net, hud.pvp_connected_mask);
#endif
            ++count;
            pace_frame(vsync, interactive, &next, &abs_next);
        }
        release_or_defer_video(renderer, video, display, &held_vf, &have_held, deferred_vfs, deferred_used);
        if (soak) {
            double elapsed = seconds() - start;
            long rss = memory_field("/proc/self/status", "VmRSS"), cma_end = memory_field("/proc/meminfo", "CmaFree");
            long delta = cma_start >= 0 && cma_end >= 0 ? cma_start - cma_end : -1;
            long cma_used = delta > 0 ? delta : 0;
            double total = rss >= 0 ? (double)(rss + cma_used) / 1024.0 : -1;
            uint64_t frames_decoded = 0;
            rfx_video_get_stats(video, &frames_decoded, NULL, NULL);
            printf("GATE3_METRICS fps=%.2f min_switch_ms=%.3f max_switch_ms=%.3f avg_switch_ms=%.3f vmrss_kb=%ld cma_used_kb=%ld cma_total_kb=%ld total_mb=%.2f switches=%" PRIu64
                   " hw_active=%d frames_decoded=%" PRIu64 "\n",
                   elapsed > 0 ? count / elapsed : 0, min, max, switches ? sum / switches : 0,
                   rss, cma_used, cma_total, total, switches, rfx_video_is_hw_active(video) ? 1 : 0, frames_decoded);
            if (count != 99 || switches != 99) failed = true;
        }
        result = failed ? 1 : 0;
    }
    goto done;
fail:
    fprintf(stderr, "Subsystem initialization failed\n");
done:
    if (!save_writer_finish()) { fprintf(stderr, "Cannot write save\n"); result = 1; }
    if (can_save && save_path && (!import_path || imported) && !save_game(save_path)) {
        fprintf(stderr, "Cannot write save\n"); result = 1;
    }
#if defined(RFX_HAVE_PVP_NET)
    if (net_ok) rfx_pvp_net_shutdown(net);
#endif
    /* Keep the last decoder buffer alive until GLES and scanout are done with it. */
    if (render_ok) rfx_render_shutdown(renderer);
    if (display_ok) rfx_display_shutdown(display);
    if (video_ok) {
        drain_deferred_videos(video, display, deferred_vfs, deferred_used, true);
        rfx_video_shutdown(video);
    }
    if (audio_ok) rfx_audio_shutdown(audio);
    if (input_ok) rfx_input_shutdown(&g_input_ctx);
    if (ada) openreflux_final();
    if (mapped) rfx_mmap_close(&g_pak);
    return result;
usage:
    print_usage(stderr, argv[0]);
    return 1;
}
