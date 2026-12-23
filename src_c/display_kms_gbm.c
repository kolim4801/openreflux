#include "rfx_platform.h"

#include <string.h>
#if defined(__linux__)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif

#if defined(RFX_BACKEND_SDL3)
#include <SDL3/SDL.h>
#include "rfx_gl.h"
#if defined(RFX_HAVE_PNG) || (defined(__linux__) && !defined(RFX_NO_PNG))
#include <png.h>
#endif
#include <stdlib.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#include <gbm.h>
#include <GLES3/gl3.h>
#include <SDL2/SDL.h>
#include <stdlib.h>
#endif

struct rfx_display_ctx {
    bool initialized, headless;
    bool vsync_paced;
    float refresh_hz;
    int viewport[4];
    bool viewport_valid;
    int default_depth_bits, default_alpha_bits;
#if defined(RFX_BACKEND_SDL3)
    bool video_initialized;
    SDL_Window *window;
    SDL_GLContext gl;
    SDL_Cursor *original_cursor;
#else
    bool wayland_initialized;
    SDL_Window *wayland_window;
    SDL_GLContext wayland_gl;
    int card_fd, render_fd;
    struct gbm_device *gbm;
    struct gbm_surface *surface;
    EGLDisplay egl_display;
    EGLContext egl_context;
    EGLSurface egl_surface;
    uint32_t connector, crtc, ui_plane, video_plane, mode_blob;
    uint32_t front_fb, video_fb;
    uint32_t ui_drm_format;
    uint32_t width, height;
    uint32_t conn_crtc, crtc_active, crtc_mode;
    struct plane_props { uint32_t fb, crtc, sx, sy, sw, sh, dx, dy, dw, dh, zpos; } ui, video;
    struct gbm_bo *front;
    bool flip_pending, nonblock_supported;
    struct gbm_bo *pending_front;
    uint32_t pending_front_fb, pending_video_fb;
    int front_video_fd, pending_video_fd;
    struct { struct gbm_bo *bo; uint32_t fb; } ui_fbs[8];
    struct vid_fb_slot { int fd; uint64_t dmabuf_epoch; uint32_t w, h, sy, suv, ouv, fb; } vid_fbs[8];
    unsigned ui_fb_next, vid_fb_next;
    bool modeset, underlay, master;
#endif
};

static struct rfx_display_ctx g_display_ctx
#if !defined(RFX_BACKEND_SDL3)
    = { .card_fd = -1, .render_fd = -1, .front_video_fd = -1, .pending_video_fd = -1 }
#endif
    ;
rfx_display_ctx_t *rfx_display_static_ctx(void) { return &g_display_ctx; }

#if !defined(RFX_BACKEND_SDL3)
static void on_page_flip(int fd, unsigned frame, unsigned sec, unsigned usec, void *data)
{
    (void)fd; (void)frame; (void)sec; (void)usec;
    ((struct rfx_display_ctx *)data)->flip_pending = false;
}

static bool wait_flip_complete(struct rfx_display_ctx *c)
{
    if (!c->flip_pending) return true;
    struct pollfd pfd = { .fd = c->card_fd, .events = POLLIN };
    drmEventContext evctx = { .version = 2, .page_flip_handler = on_page_flip };
    while (c->flip_pending && c->card_fd >= 0) {
        int rc = poll(&pfd, 1, 200);
        if (rc < 0 && errno == EINTR) continue;
        if (rc <= 0 || !(pfd.revents & POLLIN) || drmHandleEvent(c->card_fd, &evctx) != 0)
            break;
    }
    if (c->flip_pending) {
        c->nonblock_supported = false;
        return false;
    }
    if (c->pending_front) {
        if (c->front && c->surface) gbm_surface_release_buffer(c->surface, c->front);
        c->front = c->pending_front;
        c->front_fb = c->pending_front_fb;
        c->video_fb = c->pending_video_fb;
        c->front_video_fd = c->pending_video_fd;
        c->pending_video_fd = -1;
        c->pending_front = NULL;
        c->pending_front_fb = 0;
        c->pending_video_fb = 0;
    }
    return true;
}

static uint32_t property_id(int fd, uint32_t object, uint32_t type, const char *name)
{
    drmModeObjectProperties *props = drmModeObjectGetProperties(fd, object, type);
    uint32_t result = 0;
    if (!props) return 0;
    for (uint32_t i = 0; i < props->count_props; ++i) {
        drmModePropertyRes *p = drmModeGetProperty(fd, props->props[i]);
        if (p) {
            if (strcmp(p->name, name) == 0) result = p->prop_id;
            drmModeFreeProperty(p);
        }
        if (result) break;
    }
    drmModeFreeObjectProperties(props);
    return result;
}

static bool plane_properties(int fd, uint32_t id, struct plane_props *p)
{
#define PROP(member, name) p->member = property_id(fd, id, DRM_MODE_OBJECT_PLANE, name)
    PROP(fb, "FB_ID"); PROP(crtc, "CRTC_ID");
    PROP(sx, "SRC_X"); PROP(sy, "SRC_Y"); PROP(sw, "SRC_W"); PROP(sh, "SRC_H");
    PROP(dx, "CRTC_X"); PROP(dy, "CRTC_Y"); PROP(dw, "CRTC_W"); PROP(dh, "CRTC_H");
    PROP(zpos, "zpos");
#undef PROP
    return p->fb && p->crtc && p->sx && p->sy && p->sw && p->sh &&
           p->dx && p->dy && p->dw && p->dh;
}

static bool has_format(const drmModePlane *plane, uint32_t format)
{
    for (uint32_t i = 0; i < plane->count_formats; ++i)
        if (plane->formats[i] == format) return true;
    return false;
}

static drmModeModeInfo choose_mode(const drmModeConnector *conn)
{
    int selected = 0, best = 0;
    for (int i = 0; i < conn->count_modes; ++i) {
        const drmModeModeInfo *m = &conn->modes[i];
        if (m->hdisplay == 1920 && m->vdisplay == 1080) return *m;
        int rank = (m->hdisplay == 1280 && m->vdisplay == 720) ? 2 :
                   (m->type & DRM_MODE_TYPE_PREFERRED) ? 1 : 0;
        if (rank > best) {
            selected = i;
            best = rank;
        }
    }
    return conn->modes[selected];
}

static bool find_output(struct rfx_display_ctx *c)
{
    drmModeRes *res = drmModeGetResources(c->card_fd);
    if (!res) {
        perror("display: find_output: drmModeGetResources(card1)");
        return false;
    }
    drmModeModeInfo mode = {0};
    int crtc_index = -1;
    bool have_modes = false;
    for (int i = 0; i < res->count_connectors; ++i) {
        drmModeConnector *conn = drmModeGetConnector(c->card_fd, res->connectors[i]);
        if (!conn) continue;
        bool hdmi = conn->connector_type == DRM_MODE_CONNECTOR_HDMIA;
        if (conn->connection == DRM_MODE_CONNECTED && conn->count_modes > 0 &&
            (hdmi || !c->connector)) {
            have_modes = true;
            int candidate = -1;
            for (int e = 0; e < conn->count_encoders && candidate < 0; ++e) {
                drmModeEncoder *enc = drmModeGetEncoder(c->card_fd, conn->encoders[e]);
                if (!enc) continue;
                for (int j = 0; j < res->count_crtcs && j < 32; ++j)
                    if (enc->possible_crtcs & (1u << j)) { candidate = j; break; }
                drmModeFreeEncoder(enc);
            }
            if (candidate >= 0) {
                crtc_index = candidate;
                c->connector = conn->connector_id;
                mode = choose_mode(conn);
            }
        }
        bool done = hdmi && c->connector == conn->connector_id;
        drmModeFreeConnector(conn);
        if (done) break;
    }
    if (crtc_index >= 0) c->crtc = res->crtcs[crtc_index];
    drmModeFreeResources(res);
    if (!c->crtc) {
        fputs(have_modes ? "display: find_output: no_crtc: no compatible encoder/CRTC on card1\n" :
                           "display: find_output: no_modes: no connected output with modes on card1\n", stderr);
        return false;
    }
    c->width = mode.hdisplay; c->height = mode.vdisplay;
    c->refresh_hz = mode.vrefresh > 0 ? (float)mode.vrefresh : 60.0f;
    c->conn_crtc = property_id(c->card_fd, c->connector, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID");
    c->crtc_active = property_id(c->card_fd, c->crtc, DRM_MODE_OBJECT_CRTC, "ACTIVE");
    c->crtc_mode = property_id(c->card_fd, c->crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID");
    if (!c->conn_crtc || !c->crtc_active || !c->crtc_mode) {
        fprintf(stderr, "display: find_output: no_props: CRTC_ID=%u ACTIVE=%u MODE_ID=%u\n",
                c->conn_crtc, c->crtc_active, c->crtc_mode);
        return false;
    }
    if (drmModeCreatePropertyBlob(c->card_fd, &mode, sizeof(mode), &c->mode_blob)) {
        perror("display: find_output: drmModeCreatePropertyBlob");
        return false;
    }
    drmModePlaneRes *planes = drmModeGetPlaneResources(c->card_fd);
    if (!planes) {
        perror("display: find_output: no_ui_plane: drmModeGetPlaneResources");
        return false;
    }
    uint32_t mask = 1u << crtc_index;
    bool missing_props = false;
    for (uint32_t i = 0; i < planes->count_planes; ++i) {
        drmModePlane *p = drmModeGetPlane(c->card_fd, planes->planes[i]);
        if (!p) continue;
        bool argb = has_format(p, DRM_FORMAT_ARGB8888);
        if ((p->possible_crtcs & mask) && (argb || (!c->ui_plane && has_format(p, DRM_FORMAT_XRGB8888)))) {
            struct plane_props props;
            if (plane_properties(c->card_fd, p->plane_id, &props)) {
                c->ui = props;
                c->ui_plane = p->plane_id;
                c->ui_drm_format = argb ? DRM_FORMAT_ARGB8888 : DRM_FORMAT_XRGB8888;
            } else {
                missing_props = true;
            }
        }
        drmModeFreePlane(p);
        if (c->ui_drm_format == DRM_FORMAT_ARGB8888) break;
    }
    /* An opaque XRGB plane would hide the video underneath it. */
    if (c->ui_drm_format == DRM_FORMAT_ARGB8888 && c->ui.zpos) {
        for (uint32_t i = 0; i < planes->count_planes && !c->video_plane; ++i) {
            drmModePlane *p = drmModeGetPlane(c->card_fd, planes->planes[i]);
            if (!p) continue;
            if ((p->possible_crtcs & mask) && p->plane_id != c->ui_plane &&
                has_format(p, DRM_FORMAT_NV12) && plane_properties(c->card_fd, p->plane_id, &c->video) &&
                c->video.zpos) c->video_plane = p->plane_id;
            drmModeFreePlane(p);
        }
    }
    drmModeFreePlaneResources(planes);
    if (!c->ui_plane)
        fprintf(stderr, "display: find_output: no_ui_plane: CRTC %u: %s\n", c->crtc,
                missing_props ? "no_props: missing atomic plane properties" : "no ARGB8888 or XRGB8888 plane");
    return c->ui_plane != 0;
}

static uint32_t ui_gbm_format(const struct rfx_display_ctx *c)
{
    return c->ui_drm_format == DRM_FORMAT_XRGB8888 ? GBM_FORMAT_XRGB8888 : GBM_FORMAT_ARGB8888;
}

static bool bind_egl(struct rfx_display_ctx *c)
{
    if (!eglMakeCurrent(c->egl_display, c->egl_surface, c->egl_surface, c->egl_context))
        return false;
    if (!c->headless) {
        c->viewport[0] = 0;
        c->viewport[1] = 0;
        c->viewport[2] = (int)c->width;
        c->viewport[3] = (int)c->height;
        c->viewport_valid = true;
        glViewport(0, 0, c->width, c->height);
    }
    return true;
}

static bool egl_failure(const char *operation)
{
    EGLint error = eglGetError();
    fprintf(stderr, "display: init_egl: %s failed (EGL 0x%04x)\n", operation, (unsigned)error);
    return false;
}

static bool init_egl(struct rfx_display_ctx *c, bool headless)
{
    EGLint n = 0;
    EGLConfig configs[32];
    const EGLint attrs[] = { EGL_SURFACE_TYPE, headless ? EGL_PBUFFER_BIT : EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, c->ui_drm_format == DRM_FORMAT_XRGB8888 ? 0 : 8,
        EGL_DEPTH_SIZE, headless ? 0 : 16, EGL_NONE };
    const EGLint context_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    const EGLint pb_attrs[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (!get_platform) return egl_failure("eglGetProcAddress(eglGetPlatformDisplayEXT)");
    c->egl_display = get_platform(headless ? EGL_PLATFORM_SURFACELESS_MESA : EGL_PLATFORM_GBM_KHR,
                                  headless ? EGL_DEFAULT_DISPLAY : (void *)c->gbm, NULL);
    if (c->egl_display == EGL_NO_DISPLAY) return egl_failure("eglGetPlatformDisplayEXT");
    if (!eglInitialize(c->egl_display, NULL, NULL)) return egl_failure("eglInitialize");
    if (!eglBindAPI(EGL_OPENGL_ES_API)) return egl_failure("eglBindAPI");
    if (!eglChooseConfig(c->egl_display, attrs, configs, headless ? 1 : 32, &n))
        return egl_failure("eglChooseConfig");
    if (!n) {
        fprintf(stderr, "display: init_egl: no matching GLES 3 %s configuration\n",
                headless ? "pbuffer" : "window");
        return false;
    }
    EGLConfig config = configs[0];
    if (!headless) {
        EGLint i;
        for (i = 0; i < n; ++i) {
            EGLint visual;
            if (!eglGetConfigAttrib(c->egl_display, configs[i], EGL_NATIVE_VISUAL_ID, &visual)) {
                egl_failure("eglGetConfigAttrib(EGL_NATIVE_VISUAL_ID)");
                continue;
            }
            if ((uint32_t)visual == ui_gbm_format(c)) {
                config = configs[i];
                break;
            }
        }
        if (i == n)
            fprintf(stderr, "display: init_egl: no matching GBM visual (0x%x) among %d configs, trying configs[0]\n",
                    ui_gbm_format(c), n);
    }
    c->egl_context = eglCreateContext(c->egl_display, config, EGL_NO_CONTEXT, context_attrs);
    if (c->egl_context == EGL_NO_CONTEXT) return egl_failure("eglCreateContext");
    c->egl_surface = headless ? eglCreatePbufferSurface(c->egl_display, config, pb_attrs) :
        eglCreateWindowSurface(c->egl_display, config, (EGLNativeWindowType)c->surface, NULL);
    if (c->egl_surface == EGL_NO_SURFACE)
        return egl_failure(headless ? "eglCreatePbufferSurface" : "eglCreateWindowSurface(GBM)");
    if (!bind_egl(c)) return egl_failure("eglMakeCurrent");
    return true;
}

/* Fixed-size atomic request: libdrm's dynamic request builder allocates on each frame. */
struct atomic_req { uint32_t objects[4], counts[4], props[32]; uint64_t values[32]; uint32_t nobj, nprop; };
static void add(struct atomic_req *r, uint32_t object, uint32_t prop, uint64_t value)
{
    if (!prop) return;
    if (!r->nobj || r->objects[r->nobj - 1] != object) {
        r->objects[r->nobj] = object; r->counts[r->nobj++] = 0;
    }
    r->counts[r->nobj - 1]++; r->props[r->nprop] = prop; r->values[r->nprop++] = value;
}
static void add_plane(struct atomic_req *r, uint32_t id, const struct plane_props *p,
                      uint32_t crtc, uint32_t fb, uint32_t sw, uint32_t sh,
                      uint32_t dw, uint32_t dh, uint32_t z, bool set_z)
{
    add(r,id,p->fb,fb); add(r,id,p->crtc,fb ? crtc : 0);
    if (!fb) return;
    add(r,id,p->sx,0); add(r,id,p->sy,0); add(r,id,p->sw,(uint64_t)sw << 16); add(r,id,p->sh,(uint64_t)sh << 16);
    add(r,id,p->dx,0); add(r,id,p->dy,0); add(r,id,p->dw,dw); add(r,id,p->dh,dh);
    if (set_z) add(r,id,p->zpos,z);
}
static bool commit(struct rfx_display_ctx *c, uint32_t fb, uint32_t vfb, uint32_t vw,
                   uint32_t vh, bool set_z, bool modeset, bool nonblock)
{
    struct atomic_req r = {0};
    struct drm_mode_atomic a = {0};
    if (modeset) {
        add(&r,c->connector,c->conn_crtc,c->crtc);
        add(&r,c->crtc,c->crtc_active,1); add(&r,c->crtc,c->crtc_mode,c->mode_blob);
    }
    add_plane(&r,c->ui_plane,&c->ui,c->crtc,fb,c->width,c->height,c->width,c->height,1,set_z);
    if (c->video_plane) add_plane(&r,c->video_plane,&c->video,c->crtc,vfb,vw,vh,c->width,c->height,0,set_z);
    if (nonblock && !modeset) {
        a.flags = DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT;
        a.user_data = (uintptr_t)c;
    } else {
        a.flags = modeset ? DRM_MODE_ATOMIC_ALLOW_MODESET : 0;
    }
    a.count_objs = r.nobj;
    a.objs_ptr = (uintptr_t)r.objects; a.count_props_ptr = (uintptr_t)r.counts;
    a.props_ptr = (uintptr_t)r.props; a.prop_values_ptr = (uintptr_t)r.values;
    return drmIoctl(c->card_fd, DRM_IOCTL_MODE_ATOMIC, &a) == 0;
}
static void close_handle(int fd, uint32_t handle)
{
    if (handle) { struct drm_gem_close close_arg = { .handle = handle }; (void)drmIoctl(fd, DRM_IOCTL_GEM_CLOSE, &close_arg); }
}

static uint32_t get_or_add_ui_fb(struct rfx_display_ctx *c, struct gbm_bo *bo)
{
    for (unsigned i = 0; i < 8; ++i)
        if (c->ui_fbs[i].bo == bo && c->ui_fbs[i].fb) return c->ui_fbs[i].fb;
    unsigned slot, candidates;
    for (candidates = 0; candidates < 8; ++candidates) {
        slot = c->ui_fb_next++ % 8;
        uint32_t cached_fb = c->ui_fbs[slot].fb;
        if (!cached_fb || (cached_fb != c->front_fb && cached_fb != c->pending_front_fb)) break;
    }
    if (candidates == 8) return 0;
    int fd = gbm_bo_get_fd(bo);
    uint32_t handles[4] = {0}, pitches[4] = {gbm_bo_get_stride(bo)}, offsets[4] = {0}, fb = 0;
    if (fd < 0) return 0;
    int rc = drmPrimeFDToHandle(c->card_fd, fd, &handles[0]);
    close(fd);
    if (rc) return 0;
    rc = drmModeAddFB2(c->card_fd, c->width, c->height, c->ui_drm_format, handles, pitches, offsets, &fb, 0);
    close_handle(c->card_fd, handles[0]);
    if (rc) return 0;
    if (c->ui_fbs[slot].fb) drmModeRmFB(c->card_fd, c->ui_fbs[slot].fb);
    c->ui_fbs[slot].bo = bo; c->ui_fbs[slot].fb = fb;
    return fb;
}

static uint32_t get_or_add_vid_fb(struct rfx_display_ctx *c, const rfx_video_frame_t *frame)
{
    for (unsigned i = 0; i < 8; ++i)
        if (frame->dmabuf_epoch != 0 && c->vid_fbs[i].dmabuf_epoch == frame->dmabuf_epoch &&
            c->vid_fbs[i].fb && c->vid_fbs[i].fd == frame->dmabuf_fd &&
            c->vid_fbs[i].w == frame->width && c->vid_fbs[i].h == frame->height &&
            c->vid_fbs[i].sy == frame->stride_y && c->vid_fbs[i].suv == frame->stride_uv &&
            c->vid_fbs[i].ouv == frame->offset_uv) return c->vid_fbs[i].fb;
    unsigned slot, candidates;
    for (candidates = 0; candidates < 8; ++candidates) {
        slot = c->vid_fb_next++ % 8;
        uint32_t cached_fb = c->vid_fbs[slot].fb;
        if (!cached_fb || (cached_fb != c->video_fb && cached_fb != c->pending_video_fb)) break;
    }
    if (candidates == 8) return 0;
    uint32_t handle = 0, fb = 0;
    if (drmPrimeFDToHandle(c->card_fd, frame->dmabuf_fd, &handle)) return 0;
    uint32_t handles[4] = {handle, handle, 0, 0};
    uint32_t pitches[4] = {frame->stride_y, frame->stride_uv, 0, 0};
    uint32_t offsets[4] = {0, frame->offset_uv, 0, 0};
    int rc = drmModeAddFB2(c->card_fd, frame->width, frame->height, DRM_FORMAT_NV12, handles, pitches, offsets, &fb, 0);
    close_handle(c->card_fd, handle);
    if (rc) return 0;
    if (c->vid_fbs[slot].fb) drmModeRmFB(c->card_fd, c->vid_fbs[slot].fb);
    c->vid_fbs[slot].fd = frame->dmabuf_fd; c->vid_fbs[slot].w = frame->width;
    c->vid_fbs[slot].h = frame->height; c->vid_fbs[slot].sy = frame->stride_y;
    c->vid_fbs[slot].suv = frame->stride_uv; c->vid_fbs[slot].ouv = frame->offset_uv;
    c->vid_fbs[slot].dmabuf_epoch = frame->dmabuf_epoch;
    c->vid_fbs[slot].fb = fb;
    return fb;
}
#endif

#if defined(RFX_BACKEND_SDL3) && (defined(RFX_HAVE_PNG) || (defined(__linux__) && !defined(RFX_NO_PNG)))
static SDL_Cursor *load_original_cursor(void)
{
    const char *path = SDL_getenv("OPENREFLUX_CURSOR");
    if (!path || !*path) return NULL;
    png_image image = { .version = PNG_IMAGE_VERSION };
    SDL_Cursor *cursor = NULL;
    if (png_image_begin_read_from_file(&image, path) &&
        image.width > 0 && image.height > 0 && image.width <= 128 && image.height <= 128) {
        image.format = PNG_FORMAT_RGBA;
        void *pixels = malloc(PNG_IMAGE_SIZE(image));
        if (pixels && png_image_finish_read(&image, NULL, pixels, 0, NULL)) {
            SDL_Surface *surface = SDL_CreateSurfaceFrom(
                (int)image.width, (int)image.height, SDL_PIXELFORMAT_RGBA32, pixels, (int)image.width * 4);
            if (surface) {
                cursor = SDL_CreateColorCursor(surface, 0, 0);
                SDL_DestroySurface(surface);
            }
        }
        free(pixels);
    }
    png_image_free(&image);
    if (cursor && !SDL_SetCursor(cursor)) {
        SDL_DestroyCursor(cursor);
        cursor = NULL;
    }
    SDL_Log("OpenReflux: %s", cursor ? "original cursor loaded" : "using default cursor");
    return cursor;
}
#endif

void rfx_content_viewport(int width, int height, int box[4])
{
    int view_width = width;
    int view_height = height;
    if ((int64_t)width * 9 > (int64_t)height * 16)
        view_width = (int)((int64_t)height * 16 / 9);
    else
        view_height = (int)((int64_t)width * 9 / 16);
    box[0] = (width - view_width) / 2;
    box[1] = (height - view_height) / 2;
    box[2] = view_width;
    box[3] = view_height;
}

bool rfx_display_get_viewport(const rfx_display_ctx_t *c, int box[4])
{
    if (!c || !c->initialized || !c->viewport_valid || !box) return false;
    memcpy(box, c->viewport, sizeof(c->viewport));
    return true;
}

void rfx_display_get_fb_bits(const rfx_display_ctx_t *c, int *depth_bits, int *alpha_bits)
{
    if (depth_bits) *depth_bits = c && c->initialized ? c->default_depth_bits : 24;
    if (alpha_bits) *alpha_bits = c && c->initialized ? c->default_alpha_bits : 8;
}

static void video_viewport(struct rfx_display_ctx *c, int width, int height)
{
    if (width <= 0 || height <= 0) return;
    int box[4];
    rfx_content_viewport(width, height, box);
    memcpy(c->viewport, box, sizeof(box));
    c->viewport_valid = true;
    glViewport(box[0], box[1], box[2], box[3]);
}

#if !defined(RFX_BACKEND_SDL3)
static void close_wayland(rfx_display_ctx_t *c)
{
    if (c->wayland_gl) SDL_GL_DeleteContext(c->wayland_gl);
    if (c->wayland_window) SDL_DestroyWindow(c->wayland_window);
    if (c->wayland_initialized) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    c->wayland_gl = NULL;
    c->wayland_window = NULL;
    c->wayland_initialized = false;
}

static bool open_wayland(rfx_display_ctx_t *c,int width,int height)
{
    c->vsync_paced = false; c->refresh_hz = 60.0f;
    SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_ALLOW_LIBDECOR,"0");
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) return false;
    c->wayland_initialized = true;
    const char *driver = SDL_GetCurrentVideoDriver();
    if (!driver || strcmp(driver,"wayland") != 0) {
        SDL_SetError("The Wayland video driver is unavailable");
        return false;
    }
    if (SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0) != 0)
        return false;
    c->wayland_window = SDL_CreateWindow("OpenReflux",SDL_WINDOWPOS_UNDEFINED,SDL_WINDOWPOS_UNDEFINED,
        width,height,SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!c->wayland_window) return false;
    c->wayland_gl = SDL_GL_CreateContext(c->wayland_window);
    if (!c->wayland_gl || SDL_GL_MakeCurrent(c->wayland_window,c->wayland_gl) != 0)
        return false;
    /* The host loop already paces frames. The compositor owns scanout. */
    (void)SDL_GL_SetSwapInterval(0);
    int w,h;
    SDL_GL_GetDrawableSize(c->wayland_window,&w,&h);
    fprintf(stderr,"display: Wayland window %dx%d\n",w,h);
    return true;
}
#endif

bool rfx_display_init(rfx_display_ctx_t *c, int width, int height, bool headless)
{
    if (!c || width <= 0 || height <= 0) return false;
    memset(c, 0, sizeof(*c)); c->headless = headless;
#if defined(RFX_BACKEND_SDL3)
    c->refresh_hz = 60.0f;
    c->default_depth_bits = 24;
    c->default_alpha_bits = 8;
    if (!headless) {
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) goto fail;
        c->video_initialized = true;
#if defined(__APPLE__)
        if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) ||
            !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4) ||
            !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1) ||
            !SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG)) goto fail;
#elif defined(_WIN32)
        if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) ||
            !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
            !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3)) goto fail;
#else
        if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES) ||
            !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
            !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0)) goto fail;
#endif
        SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
        if (SDL_GetHintBoolean("OPENREFLUX_FULLSCREEN", false))
            flags |= SDL_WINDOW_FULLSCREEN;
        c->window = SDL_CreateWindow("OpenReflux", width, height, flags);
        if (c->window) c->gl = SDL_GL_CreateContext(c->window);
#if !defined(__APPLE__)
        if (!c->window || !c->gl) {
            if (c->window) SDL_DestroyWindow(c->window);
            c->window = NULL;
#if defined(_WIN32)
            if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES) ||
                !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
                !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0)) goto fail;
#else
            if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) ||
                !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
                !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3)) goto fail;
#endif
            c->window = SDL_CreateWindow("OpenReflux", width, height, flags);
            if (c->window) c->gl = SDL_GL_CreateContext(c->window);
        }
#endif
        if (!c->window || !c->gl || !SDL_GL_MakeCurrent(c->window, c->gl)) goto fail;
        if (!rfx_gl_load()) goto fail;
        int depth, alpha;
        if (SDL_GL_GetAttribute(SDL_GL_DEPTH_SIZE, &depth) && depth > 0)
            c->default_depth_bits = depth;
        if (SDL_GL_GetAttribute(SDL_GL_ALPHA_SIZE, &alpha))
            c->default_alpha_bits = alpha;
        if (!SDL_GL_SetSwapInterval(-1)) (void)SDL_GL_SetSwapInterval(1);
        int interval = 0;
        (void)SDL_GL_GetSwapInterval(&interval);
        c->vsync_paced = (!headless && interval != 0);
        SDL_DisplayID did = SDL_GetDisplayForWindow(c->window);
        const SDL_DisplayMode *dm = did ? SDL_GetCurrentDisplayMode(did) : NULL;
        if (dm && dm->refresh_rate > 1.0f) c->refresh_hz = dm->refresh_rate;
#if defined(RFX_HAVE_PNG) || (defined(__linux__) && !defined(RFX_NO_PNG))
        c->original_cursor = load_original_cursor();
#endif
    }
#else
    c->card_fd = -1; c->render_fd = -1;
    c->front_video_fd = -1; c->pending_video_fd = -1;
    c->refresh_hz = 60.0f; c->vsync_paced = !headless;
    c->default_depth_bits = 16;
    c->default_alpha_bits = 8;
    c->nonblock_supported = true;
    for (unsigned i = 0; i < 8; ++i) { c->vid_fbs[i].fd = -1; c->ui_fbs[i].fb = 0; }
    c->egl_display = EGL_NO_DISPLAY; c->egl_context = EGL_NO_CONTEXT; c->egl_surface = EGL_NO_SURFACE;
    const char *wayland = getenv("WAYLAND_DISPLAY");
    if (!headless && wayland && *wayland) {
        if (open_wayland(c,width,height)) {
            int depth, alpha;
            if (SDL_GL_GetAttribute(SDL_GL_DEPTH_SIZE, &depth) == 0 && depth > 0)
                c->default_depth_bits = depth;
            if (SDL_GL_GetAttribute(SDL_GL_ALPHA_SIZE, &alpha) == 0)
                c->default_alpha_bits = alpha;
            c->initialized = true;
            return true;
        }
        fprintf(stderr,"display: Wayland initialization failed: %s\n",SDL_GetError());
        close_wayland(c);
    }
    if (!headless) {
        c->card_fd = open("/dev/dri/card1", O_RDWR | O_CLOEXEC);
        if (c->card_fd < 0) {
            perror("display: open /dev/dri/card1");
            goto fail;
        }
        if (drmSetClientCap(c->card_fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) ||
            drmSetClientCap(c->card_fd, DRM_CLIENT_CAP_ATOMIC, 1)) {
            perror("display: enable universal planes and atomic KMS on card1");
            goto fail;
        }
        if (!find_output(c)) goto fail;
        c->default_alpha_bits = c->ui_drm_format == DRM_FORMAT_XRGB8888 ? 0 : 8;
        c->master = drmSetMaster(c->card_fd) == 0;
        if (!c->master) {
            perror("display: drmSetMaster(card1)");
            goto fail;
        }
        c->render_fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
        if (c->render_fd < 0) {
            fprintf(stderr, "display: open /dev/dri/renderD128 failed (%s), trying /dev/dri/card0\n", strerror(errno));
            c->render_fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
            if (c->render_fd < 0) {
                perror("display: open /dev/dri/card0");
                goto fail;
            }
        }
        c->gbm = gbm_create_device(c->render_fd);
        if (!c->gbm) {
            fprintf(stderr, "display: gbm_create_device failed on render fd %d\n", c->render_fd);
            goto fail;
        }
        c->surface = gbm_surface_create(c->gbm, c->width, c->height, ui_gbm_format(c),
                                        GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
        if (!c->surface) {
            fprintf(stderr, "display: gbm_surface_create failed (%ux%u format 0x%x, scanout and rendering)\n",
                    c->width, c->height, ui_gbm_format(c));
            goto fail;
        }
    }
    if (!init_egl(c, headless)) {
        if (!headless) goto fail;
        /* Stats-only headless runs can proceed even without a software EGL driver. */
        if (c->egl_display != EGL_NO_DISPLAY) eglTerminate(c->egl_display);
        c->egl_display = EGL_NO_DISPLAY; c->egl_context = EGL_NO_CONTEXT; c->egl_surface = EGL_NO_SURFACE;
    }
#endif
    c->initialized = true; return true;
fail:
    rfx_display_shutdown(c); return false;
}

#if defined(RFX_BACKEND_SDL3)
static void update_sdl_viewport(struct rfx_display_ctx *c)
{
    int width, height;
    if (SDL_GetWindowSizeInPixels(c->window, &width, &height)) video_viewport(c, width, height);
}
#else
static void update_wayland_viewport(struct rfx_display_ctx *c)
{
    int width,height;
    SDL_GL_GetDrawableSize(c->wayland_window, &width, &height);
    video_viewport(c, width, height);
}
#endif

void rfx_display_set_fullscreen(rfx_display_ctx_t *c, bool fullscreen)
{
#if defined(RFX_BACKEND_SDL3)
    if (!c || !c->initialized || c->headless || !c->window) return;
    (void)SDL_SetWindowFullscreen(c->window, fullscreen);
    SDL_DisplayID did = SDL_GetDisplayForWindow(c->window);
    const SDL_DisplayMode *dm = did ? SDL_GetCurrentDisplayMode(did) : NULL;
    if (dm && dm->refresh_rate > 1.0f) c->refresh_hz = dm->refresh_rate;
    int interval = 0;
    (void)SDL_GL_GetSwapInterval(&interval);
    c->vsync_paced = interval != 0;
    update_sdl_viewport(c);
#else
    (void)c; (void)fullscreen;
#endif
}

bool rfx_display_make_current(rfx_display_ctx_t *c)
{
    if (!c || !c->initialized) return false;
#if defined(RFX_BACKEND_SDL3)
    if (c->headless) return true;
    if (!SDL_GL_MakeCurrent(c->window, c->gl)) return false;
    update_sdl_viewport(c);
    return true;
#else
    if (c->wayland_window) {
        if (SDL_GL_MakeCurrent(c->wayland_window,c->wayland_gl) != 0) return false;
        update_wayland_viewport(c);
        return true;
    }
    return c->egl_display == EGL_NO_DISPLAY ? c->headless : bind_egl(c);
#endif
}

bool rfx_display_present(rfx_display_ctx_t *c, const rfx_video_frame_t *frame)
{
    if (!c || !c->initialized) return false;
#if defined(RFX_BACKEND_SDL3)
    (void)frame;
    if (c->headless) return true;
    if (!SDL_GL_SwapWindow(c->window)) return false;
    update_sdl_viewport(c);
    return true;
#else
    if (c->wayland_window) {
        SDL_GL_SwapWindow(c->wayland_window);
        update_wayland_viewport(c);
        return true;
    }
    if (c->headless) return c->egl_display == EGL_NO_DISPLAY || eglSwapBuffers(c->egl_display, c->egl_surface) == EGL_TRUE;
    if (!wait_flip_complete(c)) {
        bool recovered = commit(c, c->pending_front_fb, 0, 0, 0, false, false, false);
        if (!recovered)
            recovered = commit(c, c->pending_front_fb, 0, 0, 0, false, true, false);
        if (!recovered) return false;
        if (c->front && c->front != c->pending_front && c->surface)
            gbm_surface_release_buffer(c->surface, c->front);
        c->front = c->pending_front;
        c->front_fb = c->pending_front_fb;
        c->video_fb = 0;
        c->front_video_fd = -1; c->pending_video_fd = -1;
        c->pending_front = NULL;
        c->pending_front_fb = 0;
        c->pending_video_fb = 0;
        c->flip_pending = false;
        c->modeset = true;
        c->underlay = false;
    }
    if (!eglSwapBuffers(c->egl_display, c->egl_surface)) return false;
    struct gbm_bo *bo = gbm_surface_lock_front_buffer(c->surface);
    if (!bo) return false;
    uint32_t fb = get_or_add_ui_fb(c, bo), vfb = 0;
    if (!fb) { gbm_surface_release_buffer(c->surface, bo); return false; }
    if (c->video_plane && frame && frame->valid && frame->is_dmabuf && frame->dmabuf_fd >= 0 &&
        frame->width && frame->height && frame->stride_y && frame->stride_uv)
        vfb = get_or_add_vid_fb(c, frame);
    int submitted_vfd = vfb ? frame->dmabuf_fd : -1;
    bool do_modeset = !c->modeset;
    bool nonblock = c->nonblock_supported && !do_modeset;
    uint32_t vw = vfb ? frame->width : 0, vh = vfb ? frame->height : 0;
    bool ok = commit(c, fb, vfb, vw, vh, vfb != 0, do_modeset, nonblock);
    bool used_nonblock = ok && nonblock;
    if (!ok && nonblock) {
        int error = errno;
        if (error == EINVAL || error == EOPNOTSUPP) c->nonblock_supported = false;
        if (!c->nonblock_supported || error == EBUSY)
            ok = commit(c, fb, vfb, vw, vh, vfb != 0, false, false);
    }
    if (!ok && !do_modeset)
        ok = commit(c, fb, vfb, vw, vh, vfb != 0, true, false);
    if (!ok && vfb) {
        vfb = 0;
        submitted_vfd = -1;
        ok = commit(c, fb, 0, 0, 0, false, do_modeset, false);
        if (!ok && !do_modeset) ok = commit(c, fb, 0, 0, 0, false, true, false);
    }
    if (!ok) { gbm_surface_release_buffer(c->surface, bo); c->underlay = false; return false; }
    if (used_nonblock) {
        c->flip_pending = true;
        c->pending_front = bo;
        c->pending_front_fb = fb;
        c->pending_video_fb = vfb;
        c->pending_video_fd = submitted_vfd;
    } else {
        if (c->front) gbm_surface_release_buffer(c->surface, c->front);
        c->front = bo; c->front_fb = fb; c->video_fb = vfb;
        c->front_video_fd = submitted_vfd; c->pending_video_fd = -1;
    }
    c->modeset = true; c->underlay = vfb != 0;
    return true;
#endif
}

bool rfx_display_is_headless(const rfx_display_ctx_t *c) { return c && c->headless; }

void rfx_display_get_egl(const rfx_display_ctx_t *c, void **dpy, void **surf, void **ctx_out)
{
#if defined(__linux__)
#if defined(RFX_BACKEND_SDL3)
    EGLDisplay d = EGL_NO_DISPLAY;
    EGLSurface s = EGL_NO_SURFACE;
    EGLContext x = EGL_NO_CONTEXT;
    if (c && c->initialized && !c->headless && c->gl) {
        d = eglGetCurrentDisplay();
        s = eglGetCurrentSurface(EGL_DRAW);
        x = eglGetCurrentContext();
        if (x == EGL_NO_CONTEXT) x = (EGLContext)c->gl;
    }
#else
    EGLDisplay d = c ? c->egl_display : EGL_NO_DISPLAY;
    EGLSurface s = c ? c->egl_surface : EGL_NO_SURFACE;
    EGLContext x = c ? c->egl_context : EGL_NO_CONTEXT;
    if (c && c->wayland_gl) {
        d = eglGetCurrentDisplay();
        s = eglGetCurrentSurface(EGL_DRAW);
        x = eglGetCurrentContext();
    }
#endif
    if (dpy) *dpy = d;
    if (surf) *surf = s;
    if (ctx_out) *ctx_out = x;
#else
    (void)c;
    if (dpy) *dpy = NULL;
    if (surf) *surf = NULL;
    if (ctx_out) *ctx_out = NULL;
#endif
}

bool rfx_display_is_vsync_paced(const rfx_display_ctx_t *c)
{
    return c && c->initialized && c->vsync_paced;
}

float rfx_display_refresh_hz(const rfx_display_ctx_t *c)
{
    return (c && c->initialized && c->refresh_hz > 1.0f) ? c->refresh_hz : 60.0f;
}

bool rfx_display_is_underlay_active(const rfx_display_ctx_t *c)
{
#if defined(RFX_BACKEND_SDL3)
    (void)c; return false;
#else
    return c && c->initialized && c->underlay;
#endif
}

bool rfx_display_is_video_fd_busy(const rfx_display_ctx_t *c, int dmabuf_fd)
{
#if defined(RFX_BACKEND_SDL3)
    (void)c; (void)dmabuf_fd; return false;
#else
    return c && c->initialized && dmabuf_fd >= 0 &&
        (dmabuf_fd == c->front_video_fd || dmabuf_fd == c->pending_video_fd);
#endif
}

void rfx_display_shutdown(rfx_display_ctx_t *c)
{
    if (!c) return;
#if defined(RFX_BACKEND_SDL3)
    if (c->original_cursor) SDL_DestroyCursor(c->original_cursor);
    if (c->gl) SDL_GL_DestroyContext(c->gl);
    if (c->window) SDL_DestroyWindow(c->window);
    if (c->video_initialized) SDL_QuitSubSystem(SDL_INIT_VIDEO);
#else
    bool flip_settled = wait_flip_complete(c);
    bool teardown_ok = false;
    close_wayland(c);
    if (c->egl_display != EGL_NO_DISPLAY) {
        eglMakeCurrent(c->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (c->egl_surface != EGL_NO_SURFACE) eglDestroySurface(c->egl_display, c->egl_surface);
        if (c->egl_context != EGL_NO_CONTEXT) eglDestroyContext(c->egl_display, c->egl_context);
        eglTerminate(c->egl_display);
    }
    if (c->card_fd >= 0) {
        if (c->modeset) {
            struct atomic_req r = {0}; struct drm_mode_atomic a = {0};
            add(&r,c->connector,c->conn_crtc,0); add(&r,c->crtc,c->crtc_active,0); add(&r,c->crtc,c->crtc_mode,0);
            add_plane(&r,c->ui_plane,&c->ui,0,0,0,0,0,0,0,false);
            if (c->video_plane) add_plane(&r,c->video_plane,&c->video,0,0,0,0,0,0,0,false);
            a.flags = DRM_MODE_ATOMIC_ALLOW_MODESET; a.count_objs = r.nobj; a.objs_ptr = (uintptr_t)r.objects;
            a.count_props_ptr = (uintptr_t)r.counts; a.props_ptr = (uintptr_t)r.props; a.prop_values_ptr = (uintptr_t)r.values;
            teardown_ok = drmIoctl(c->card_fd, DRM_IOCTL_MODE_ATOMIC, &a) == 0;
        }
        if (flip_settled || teardown_ok) {
            for (unsigned i = 0; i < 8; ++i) {
                if (c->ui_fbs[i].fb) drmModeRmFB(c->card_fd, c->ui_fbs[i].fb);
                if (c->vid_fbs[i].fb) drmModeRmFB(c->card_fd, c->vid_fbs[i].fb);
                c->ui_fbs[i].fb = 0; c->vid_fbs[i].fb = 0;
            }
        }
        if (c->mode_blob) drmModeDestroyPropertyBlob(c->card_fd, c->mode_blob);
        if (c->master) drmDropMaster(c->card_fd);
    }
    if (flip_settled || teardown_ok) {
        c->front_video_fd = -1; c->pending_video_fd = -1;
        if (c->surface && c->pending_front && c->pending_front != c->front)
            gbm_surface_release_buffer(c->surface, c->pending_front);
        if (c->front && c->surface) gbm_surface_release_buffer(c->surface, c->front);
    } else {
        fprintf(stderr, "KMS shutdown: flip and teardown did not complete; retaining framebuffer locks\n");
    }
    if (c->surface) gbm_surface_destroy(c->surface);
    if (c->gbm) gbm_device_destroy(c->gbm);
    if (c->render_fd >= 0) close(c->render_fd);
    if (c->card_fd >= 0) close(c->card_fd);
#endif
    memset(c, 0, sizeof(*c));
#if !defined(RFX_BACKEND_SDL3)
    c->card_fd = -1; c->render_fd = -1;
    c->front_video_fd = -1; c->pending_video_fd = -1;
#endif
}
