#define _POSIX_C_SOURCE 200809L
#include "rfx_platform.h"
#include <math.h>
#include <string.h>

#if defined(RFX_BACKEND_SDL3)
#include <SDL3/SDL.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <SDL2/SDL.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

static bool pulse_keys[4];

static void pointer_position(rfx_pointer_event_t *pointer, Uint32 window_id,
                             float x, float y, bool normalized, bool activate)
{
    if (pointer->activate) return;
    *pointer = (rfx_pointer_event_t){.x = -1, .y = -1, .present = true, .activate = activate};

    SDL_Window *window = SDL_GetWindowFromID(window_id);
    if (!window) return;
    int width, height, drawable_width, drawable_height;
#if defined(RFX_BACKEND_SDL3)
    if (!SDL_GetWindowSize(window, &width, &height) ||
        !SDL_GetWindowSizeInPixels(window, &drawable_width, &drawable_height)) return;
#else
    SDL_GetWindowSize(window, &width, &height);
    SDL_GL_GetDrawableSize(window, &drawable_width, &drawable_height);
#endif
    if (width <= 0 || height <= 0 || drawable_width <= 0 || drawable_height <= 0) return;
    int box[4];
    rfx_content_viewport(drawable_width, drawable_height, box);
    if (box[2] <= 0 || box[3] <= 0) return;

    const float px = x * drawable_width / (normalized ? 1 : width);
    const float py = y * drawable_height / (normalized ? 1 : height);
    const int top = drawable_height - box[1] - box[3];
    pointer->x = (px - box[0]) * 1280 / box[2];
    pointer->y = (py - top) * 720 / box[3];
}

static void touch_event(rfx_input_ctx_t *ctx, rfx_input_frame_t *frame,
                        rfx_pointer_event_t *pointer, const SDL_TouchFingerEvent *event,
                        bool down, bool up)
{
#if defined(RFX_BACKEND_SDL3)
    const uint64_t touch_id = event->touchID, finger_id = event->fingerID;
#else
    const uint64_t touch_id = (uint64_t)event->touchId, finger_id = (uint64_t)event->fingerId;
#endif
    if (touch_id == (uint64_t)SDL_MOUSE_TOUCHID) return;
    if (down && !ctx->touch_active) {
        ctx->touch_id = touch_id;
        ctx->finger_id = finger_id;
        ctx->touch_active = true;
        ctx->touch_dragged = false;
        ctx->touch_start_x = event->x;
        ctx->touch_start_y = event->y;
    }
    if (!ctx->touch_active || ctx->touch_id != touch_id || ctx->finger_id != finger_id) return;
    if (fabsf(event->x - ctx->touch_start_x) > .015f ||
        fabsf(event->y - ctx->touch_start_y) > .025f) ctx->touch_dragged = true;
    const bool tap = up && !ctx->touch_dragged;
    pointer_position(pointer, event->windowID, event->x, event->y, true, tap);
    if (!down && !up && ctx->touch_dragged) {
        frame->look_yaw_delta += event->dx * 1280;
        frame->look_pitch_delta += event->dy * 720;
    }
    if (up) ctx->touch_active = false;
}

static void direction(rfx_input_ctx_t *ctx, unsigned key, bool down, bool pulse)
{
    ctx->keys[key] = down;
    if (pulse) pulse_keys[key] = true;
}

static void cursor(rfx_input_ctx_t *ctx, int delta)
{
    int slot = (int)ctx->cursor_slot + delta;
    if (slot < 0) slot = 0;
    if (slot >= RFX_MAX_HAND_CARDS) slot = RFX_MAX_HAND_CARDS - 1;
    ctx->cursor_slot = (uint8_t)slot;
}

#if defined(RFX_BACKEND_SDL3)
static void stick_pair(SDL_Gamepad *pad, SDL_GamepadAxis ax, SDL_GamepadAxis ay, float *ox, float *oy)
{
    const Sint16 raw_x = SDL_GetGamepadAxis(pad, ax);
    const Sint16 raw_y = SDL_GetGamepadAxis(pad, ay);
    const float x = raw_x < 0 ? (float)raw_x / 32768.0f : (float)raw_x / 32767.0f;
    const float y = raw_y < 0 ? (float)raw_y / 32768.0f : (float)raw_y / 32767.0f;
    const float magnitude = sqrtf(x * x + y * y);
    const float dead_zone = 0.18f;
    if (magnitude <= dead_zone) {
        *ox = 0.0f;
        *oy = 0.0f;
        return;
    }
    const float radius = fminf(magnitude, 1.0f);
    const float normalized = (radius - dead_zone) / (1.0f - dead_zone);
    const float curved = normalized * (0.45f + 0.55f * normalized * normalized);
    const float scale = curved / magnitude;
    *ox = x * scale;
    *oy = y * scale;
}

static void open_gamepad(rfx_input_ctx_t *ctx, SDL_JoystickID id)
{
    if (SDL_GetGamepadFromID(id)) return;
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) {
        if (ctx->gamepads[i]) continue;
        ctx->gamepads[i] = SDL_OpenGamepad(id);
        return;
    }
}
#endif

#if !defined(RFX_BACKEND_SDL3)
#define BITS_PER_LONG (sizeof(unsigned long) * 8U)
#define BIT_WORDS(n) (((n) + BITS_PER_LONG - 1U) / BITS_PER_LONG)
static bool has_bit(const unsigned long *bits, unsigned int bit)
{
    return (bits[bit / BITS_PER_LONG] & (1UL << (bit % BITS_PER_LONG))) != 0;
}
static void key_event(rfx_input_ctx_t *ctx, rfx_input_frame_t *frame, unsigned code, int value, unsigned device)
{
    bool down = value != 0;
    switch (code) {
    case KEY_A: case KEY_LEFT: case BTN_DPAD_LEFT: direction(ctx, 0, down, value == 1); break;
    case KEY_D: case KEY_RIGHT: case BTN_DPAD_RIGHT: direction(ctx, 1, down, value == 1); break;
    case KEY_W: case KEY_UP: case BTN_DPAD_UP: direction(ctx, 2, down, value == 1); break;
    case KEY_S: case KEY_DOWN: case BTN_DPAD_DOWN: direction(ctx, 3, down, value == 1); break;
    case KEY_RIGHTSHIFT: ctx->turbo_key = down; break;
    case BTN_TR2: ctx->turbo_device[device] = down; break;
    default: break;
    }
    if (value != 1) return;
    switch (code) {
    case KEY_ENTER: case KEY_SPACE: case BTN_SOUTH: frame->buttons_pressed |= RFX_BTN_CONFIRM; break;
    case KEY_ESC: case KEY_TAB: case KEY_O: case BTN_START: case BTN_EAST: frame->buttons_pressed |= RFX_BTN_CANCEL; break;
    case KEY_C: case BTN_NORTH: frame->buttons_pressed |= RFX_BTN_CHANGE; break;
    case KEY_E: case KEY_F: case BTN_WEST: frame->buttons_pressed |= RFX_BTN_INTERACT; break;
    case KEY_F1: frame->buttons_pressed |= RFX_BTN_FLOWCHART; break;
    case KEY_M: frame->buttons_pressed |= RFX_BTN_MIRROR; break;
    case KEY_F2: case BTN_SELECT: frame->buttons_pressed |= RFX_BTN_ODDS_HUD; break;
    case KEY_F11: ctx->pending_hotkeys |= RFX_HOTKEY_FULLSCREEN; break;
    case KEY_F3: ctx->pending_hotkeys |= RFX_HOTKEY_FPS; break;
    case KEY_F9: ctx->pending_hotkeys |= RFX_HOTKEY_MUTE; break;
    case KEY_R: case KEY_V: frame->buttons_pressed |= RFX_BTN_VIEW_HAND; break;
    case KEY_LEFT: case BTN_DPAD_LEFT: cursor(ctx, -1); break;
    case KEY_RIGHT: case BTN_DPAD_RIGHT: cursor(ctx, 1); break;
    default:
        if (code >= KEY_1 && code <= KEY_9) frame->buttons_pressed |= RFX_BTN_CARD(code - KEY_1);
        else if (code == KEY_0) frame->buttons_pressed |= RFX_BTN_CARD(9);
        break;
    }
}
static unsigned wayland_key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_LEFT: return KEY_LEFT;
    case SDLK_RIGHT: return KEY_RIGHT;
    case SDLK_UP: return KEY_UP;
    case SDLK_DOWN: return KEY_DOWN;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SELECT: return KEY_ENTER;
    case SDLK_SPACE: return KEY_SPACE;
    case SDLK_ESCAPE: case SDLK_AC_BACK: return KEY_ESC;
    case SDLK_TAB: return KEY_TAB;
    case SDLK_a: return KEY_A;
    case SDLK_d: return KEY_D;
    case SDLK_w: return KEY_W;
    case SDLK_s: return KEY_S;
    case SDLK_c: return KEY_C;
    case SDLK_e: return KEY_E;
    case SDLK_f: return KEY_F;
    case SDLK_F1: return KEY_F1;
    case SDLK_F11: return KEY_F11;
    case SDLK_F3: return KEY_F3;
    case SDLK_F9: return KEY_F9;
    case SDLK_m: return KEY_M;
    case SDLK_o: return KEY_O;
    case SDLK_r: return KEY_R;
    case SDLK_v: return KEY_V;
    case SDLK_RSHIFT: return KEY_RIGHTSHIFT;
    case SDLK_0: return KEY_0;
    default: return key >= SDLK_1 && key <= SDLK_9 ? KEY_1 + (unsigned)(key - SDLK_1) : 0;
    }
}

static void wayland_input(rfx_input_ctx_t *ctx, rfx_input_frame_t *frame,
                          rfx_pointer_event_t *pointer, bool *quit)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT:
            *quit = true;
            break;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_CLOSE) *quit = true;
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                memset(ctx->keys,0,sizeof ctx->keys);
                ctx->turbo_key = false;
                ctx->touch_active = false;
            }
            break;
        case SDL_KEYDOWN: case SDL_KEYUP: {
            unsigned code = wayland_key(event.key.keysym.sym);
            if (code) key_event(ctx,frame,code,event.type == SDL_KEYUP ? 0 : event.key.repeat ? 2 : 1,0);
            break;
        }
        case SDL_MOUSEMOTION:
            if (event.motion.which == SDL_TOUCH_MOUSEID) break;
            frame->look_yaw_delta += event.motion.xrel;
            frame->look_pitch_delta += event.motion.yrel;
            pointer_position(pointer, event.motion.windowID, event.motion.x, event.motion.y, false, false);
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (event.button.which == SDL_TOUCH_MOUSEID) break;
            if (event.button.button == SDL_BUTTON_LEFT)
                pointer_position(pointer, event.button.windowID, event.button.x, event.button.y, false, true);
            else if (event.button.button == SDL_BUTTON_RIGHT) frame->buttons_pressed |= RFX_BTN_CANCEL;
            break;
        case SDL_FINGERDOWN: case SDL_FINGERUP: case SDL_FINGERMOTION:
            touch_event(ctx, frame, pointer, &event.tfinger,
                        event.type == SDL_FINGERDOWN, event.type == SDL_FINGERUP);
            break;
        default: break;
        }
    }
}

static void stdin_event(rfx_input_ctx_t *ctx, rfx_input_frame_t *frame, unsigned char c, bool *quit)
{
    unsigned code = 0;
    if (c >= '1' && c <= '9') code = KEY_1 + c - '1';
    else if (c == '0') code = KEY_0;
    else switch (c) {
    case '\n': case '\r': case ' ': code = KEY_ENTER; break;
    case 27: case '\t': code = KEY_ESC; break;
    case 'c': code = KEY_C; break; case 'e': case 'f': code = KEY_E; break;
    case 'm': code = KEY_M; break;
    case 'o': code = KEY_O; break; case 'r': case 'v': code = KEY_R; break;
    case 'a': frame->move_x = -1; return; case 'd': frame->move_x = 1; return;
    case 'w': frame->move_y = -1; return; case 's': frame->move_y = 1; return;
    case 'q': *quit = true; return;
    default: return;
    }
    key_event(ctx, frame, code, 1, 0);
}
#endif

bool rfx_input_init(rfx_input_ctx_t *ctx, bool headless)
{
    memset(pulse_keys, 0, sizeof pulse_keys);
    if (!ctx) return false;
    memset(ctx, 0, sizeof *ctx);
    ctx->headless = headless;
    ctx->stdin_flags = -1;
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) ctx->fds[i] = -1;
    if (headless) return true;
#if defined(RFX_BACKEND_SDL3)
    if (!SDL_InitSubSystem(SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) return false;
    ctx->sdl_initialized = true;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    if (ids) {
        for (int i = 0; i < count; ++i) open_gamepad(ctx, ids[i]);
        SDL_free(ids);
    }
#else
    bool found = false;
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) {
        char path[32];
        (void)snprintf(path, sizeof path, "/dev/input/event%u", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long ev[BIT_WORDS(EV_MAX + 1)] = {0};
        unsigned long keys[BIT_WORDS(KEY_MAX + 1)] = {0};
        unsigned long absbits[BIT_WORDS(ABS_MAX + 1)] = {0};
        if (ioctl(fd, EVIOCGBIT(0, sizeof ev), ev) < 0) { close(fd); continue; }
        if (has_bit(ev, EV_KEY)) (void)ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        if (has_bit(ev, EV_ABS)) (void)ioctl(fd, EVIOCGBIT(EV_ABS, sizeof absbits), absbits);
        const bool keyboard = has_bit(keys, KEY_A);
        const bool gamepad = has_bit(keys, BTN_GAMEPAD);
        const bool touch = has_bit(keys, BTN_TOUCH) || has_bit(absbits, ABS_MT_POSITION_X);
        if (!keyboard && !gamepad && (touch || !has_bit(absbits, ABS_X))) { close(fd); continue; }
        ctx->fds[i] = fd; found = true;
        ctx->keyboard_device[i] = keyboard && !gamepad;
        const unsigned codes[4] = { ABS_X, ABS_Y, ABS_RX, ABS_RY };
        for (unsigned j = 0; j < 4; ++j) {
            struct input_absinfo info;
            if (has_bit(absbits, codes[j]) && ioctl(fd, EVIOCGABS(codes[j]), &info) == 0) {
                ctx->axis_min[i][j] = info.minimum; ctx->axis_max[i][j] = info.maximum;
            }
        }
    }
    if (!found) {
        ctx->stdin_flags = fcntl(STDIN_FILENO, F_GETFL);
        if (ctx->stdin_flags >= 0 && fcntl(STDIN_FILENO, F_SETFL, ctx->stdin_flags | O_NONBLOCK) == 0) ctx->stdin_active = true;
    }
#endif
    return true;
}

void rfx_input_poll(rfx_input_ctx_t *ctx, rfx_input_frame_t *out_frame,
                    rfx_pointer_event_t *pointer, bool *out_quit)
{
    memset(pulse_keys, 0, sizeof pulse_keys);
    if (!ctx || !out_frame || !pointer || !out_quit) return;
    *out_frame = (rfx_input_frame_t){0};
    *pointer = (rfx_pointer_event_t){0};
    *out_quit = false;
    if (ctx->headless) return;
#if defined(RFX_BACKEND_SDL3)
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT) *out_quit = true;
        else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_FINGER_CANCELED) {
            ctx->touch_active = false;
        } else if (e.type == SDL_EVENT_MOUSE_MOTION && e.motion.which != SDL_TOUCH_MOUSEID) {
            out_frame->look_yaw_delta += e.motion.xrel;
            out_frame->look_pitch_delta += e.motion.yrel;
            pointer_position(pointer, e.motion.windowID, e.motion.x, e.motion.y, false, false);
        } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.which != SDL_TOUCH_MOUSEID) {
            if (e.button.button == SDL_BUTTON_LEFT)
                pointer_position(pointer, e.button.windowID, e.button.x, e.button.y, false, true);
            else if (e.button.button == SDL_BUTTON_RIGHT) out_frame->buttons_pressed |= RFX_BTN_CANCEL;
        } else if (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_UP ||
                   e.type == SDL_EVENT_FINGER_MOTION) {
            touch_event(ctx, out_frame, pointer, &e.tfinger,
                        e.type == SDL_EVENT_FINGER_DOWN, e.type == SDL_EVENT_FINGER_UP);
        }
        else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) {
            bool down = e.type == SDL_EVENT_KEY_DOWN;
            SDL_Keycode key = e.key.key;
            switch (key) {
            case SDLK_A: case SDLK_LEFT: direction(ctx, 0, down, down && !e.key.repeat); break; case SDLK_D: case SDLK_RIGHT: direction(ctx, 1, down, down && !e.key.repeat); break;
            case SDLK_W: case SDLK_UP: direction(ctx, 2, down, down && !e.key.repeat); break; case SDLK_S: case SDLK_DOWN: direction(ctx, 3, down, down && !e.key.repeat); break;
            case SDLK_RSHIFT: ctx->turbo_key = down; break; default: break;
            }
            if (!down || e.key.repeat) continue;
            switch (key) {
            case SDLK_RETURN: case SDLK_KP_ENTER:
                if (e.key.mod & SDL_KMOD_ALT) ctx->pending_hotkeys |= RFX_HOTKEY_FULLSCREEN;
                else out_frame->buttons_pressed |= RFX_BTN_CONFIRM;
                break;
            case SDLK_SPACE: out_frame->buttons_pressed |= RFX_BTN_CONFIRM; break;
            case SDLK_ESCAPE: case SDLK_TAB: case SDLK_O: out_frame->buttons_pressed |= RFX_BTN_CANCEL; break;
            case SDLK_C: out_frame->buttons_pressed |= RFX_BTN_CHANGE; break;
            case SDLK_E: case SDLK_F: out_frame->buttons_pressed |= RFX_BTN_INTERACT; break;
            case SDLK_F1: out_frame->buttons_pressed |= RFX_BTN_FLOWCHART; break;
            case SDLK_M: out_frame->buttons_pressed |= RFX_BTN_MIRROR; break;
            case SDLK_F2: out_frame->buttons_pressed |= RFX_BTN_ODDS_HUD; break;
            case SDLK_F11: ctx->pending_hotkeys |= RFX_HOTKEY_FULLSCREEN; break;
            case SDLK_F3: ctx->pending_hotkeys |= RFX_HOTKEY_FPS; break;
            case SDLK_F9: ctx->pending_hotkeys |= RFX_HOTKEY_MUTE; break;
            case SDLK_R: case SDLK_V: out_frame->buttons_pressed |= RFX_BTN_VIEW_HAND; break;
            case SDLK_LEFT: cursor(ctx, -1); break; case SDLK_RIGHT: cursor(ctx, 1); break;
            default: if (key >= SDLK_1 && key <= SDLK_9) out_frame->buttons_pressed |= RFX_BTN_CARD(key - SDLK_1); else if (key == SDLK_0) out_frame->buttons_pressed |= RFX_BTN_CARD(9); break;
            }
        } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
            bool down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
            switch (e.gbutton.button) {
            case SDL_GAMEPAD_BUTTON_SOUTH: if (down) out_frame->buttons_pressed |= RFX_BTN_CONFIRM; break;
            case SDL_GAMEPAD_BUTTON_START: case SDL_GAMEPAD_BUTTON_EAST: if (down) out_frame->buttons_pressed |= RFX_BTN_CANCEL; break;
            case SDL_GAMEPAD_BUTTON_WEST: if (down) out_frame->buttons_pressed |= RFX_BTN_INTERACT; break;
            case SDL_GAMEPAD_BUTTON_NORTH: if (down) out_frame->buttons_pressed |= RFX_BTN_CHANGE; break;
            case SDL_GAMEPAD_BUTTON_BACK: if (down) out_frame->buttons_pressed |= RFX_BTN_ODDS_HUD; break;
            case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: if (down) out_frame->buttons_pressed |= RFX_BTN_MIRROR; break;
            case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: if (down) out_frame->buttons_pressed |= RFX_BTN_FLOWCHART; break;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT: direction(ctx, 0, down, down); if (down) cursor(ctx, -1); break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: direction(ctx, 1, down, down); if (down) cursor(ctx, 1); break;
            case SDL_GAMEPAD_BUTTON_DPAD_UP: direction(ctx, 2, down, down); break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN: direction(ctx, 3, down, down); break;
            default: break;
            }
        } else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
            open_gamepad(ctx, e.gdevice.which);
        }
    }
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) {
        SDL_Gamepad *pad = ctx->gamepads[i];
        if (!pad) continue;
        if (!SDL_GamepadConnected(pad)) {
            SDL_CloseGamepad(pad);
            ctx->gamepads[i] = NULL;
            memset(ctx->axes[i], 0, sizeof(ctx->axes[i]));
            ctx->turbo_device[i] = false;
            continue;
        }
        const float previous_x = ctx->axes[i][0];
        float next_x, next_y, right_x, right_y;
        stick_pair(pad, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, &next_x, &next_y);
        stick_pair(pad, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, &right_x, &right_y);
        if (next_x < -0.5f && previous_x >= -0.5f) cursor(ctx, -1);
        if (next_x > 0.5f && previous_x <= 0.5f) cursor(ctx, 1);
        ctx->axes[i][0] = next_x;
        ctx->axes[i][1] = next_y;
        ctx->axes[i][2] = 2.8f * right_x;
        ctx->axes[i][3] = 2.8f * right_y;
        ctx->turbo_device[i] = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16384;
    }
#else
    bool wayland = SDL_WasInit(SDL_INIT_VIDEO) != 0;
    if (wayland) wayland_input(ctx, out_frame, pointer, out_quit);
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) {
        if (ctx->fds[i] < 0) continue;
        struct input_event ev;
        ssize_t n;
        while ((n = read(ctx->fds[i], &ev, sizeof ev)) == (ssize_t)sizeof ev) {
            if (ev.type == EV_KEY && (!wayland || !ctx->keyboard_device[i]))
                key_event(ctx,out_frame,ev.code,ev.value,i);
            else if (ev.type == EV_ABS) {
                int j = ev.code == ABS_X ? 0 : ev.code == ABS_Y ? 1 : ev.code == ABS_RX ? 2 : ev.code == ABS_RY ? 3 : -1;
                if (j >= 0 && ctx->axis_max[i][j] > ctx->axis_min[i][j]) {
                    double lo = ctx->axis_min[i][j], hi = ctx->axis_max[i][j];
                    float v = (float)(2.0 * ((double)ev.value - lo) / (hi - lo) - 1.0);
                    if (v > 1) v = 1;
                    if (v < -1) v = -1;
                    ctx->axes[i][j] = v > -0.1f && v < 0.1f ? 0 : v;
                }
            }
        }
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            close(ctx->fds[i]); ctx->fds[i] = -1; ctx->turbo_device[i] = false; memset(ctx->axes[i], 0, sizeof ctx->axes[i]);
        }
    }
    if (ctx->stdin_active) {
        unsigned char buf[64]; ssize_t n;
        while ((n = read(STDIN_FILENO, buf, sizeof buf)) > 0) for (ssize_t j = 0; j < n; ++j) stdin_event(ctx, out_frame, buf[j], out_quit);
    }
#endif
    out_frame->move_x += (float)(ctx->keys[1] || pulse_keys[1]) - (float)(ctx->keys[0] || pulse_keys[0]);
    out_frame->move_y += (float)(ctx->keys[3] || pulse_keys[3]) - (float)(ctx->keys[2] || pulse_keys[2]);
    out_frame->turbo_hold = ctx->turbo_key;
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) {
        out_frame->move_x += ctx->axes[i][0]; out_frame->move_y += ctx->axes[i][1];
        out_frame->look_yaw_delta += ctx->axes[i][2]; out_frame->look_pitch_delta += ctx->axes[i][3];
        if (ctx->turbo_device[i]) out_frame->turbo_hold = 1;
    }
    out_frame->cursor_slot = ctx->cursor_slot;
}

uint32_t rfx_input_take_hotkeys(rfx_input_ctx_t *ctx)
{
    if (!ctx) return 0;
    uint32_t h = ctx->pending_hotkeys;
    ctx->pending_hotkeys = 0;
    return h;
}

void rfx_input_rumble(rfx_input_ctx_t *ctx, uint16_t low_freq, uint16_t high_freq, uint32_t duration_ms)
{
#if defined(RFX_BACKEND_SDL3)
    if (!ctx || ctx->headless) return;
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) {
        SDL_Gamepad *pad = ctx->gamepads[i];
        if (pad && SDL_GamepadConnected(pad))
            (void)SDL_RumbleGamepad(pad, low_freq, high_freq, duration_ms);
    }
#else
    (void)ctx; (void)low_freq; (void)high_freq; (void)duration_ms;
#endif
}

void rfx_input_shutdown(rfx_input_ctx_t *ctx)
{
    if (!ctx) return;
#if defined(RFX_BACKEND_SDL3)
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) if (ctx->gamepads[i]) { SDL_CloseGamepad(ctx->gamepads[i]); ctx->gamepads[i] = NULL; }
    if (ctx->sdl_initialized) SDL_QuitSubSystem(SDL_INIT_EVENTS | SDL_INIT_GAMEPAD);
#else
    for (unsigned i = 0; i < RFX_INPUT_DEVICES; ++i) if (ctx->fds[i] >= 0) { close(ctx->fds[i]); ctx->fds[i] = -1; }
    if (ctx->stdin_active) (void)fcntl(STDIN_FILENO, F_SETFL, ctx->stdin_flags);
    ctx->stdin_active = false;
#endif
}
