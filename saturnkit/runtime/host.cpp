// saturnkit runtime — the host: a window (SDL3, OpenGL 4.5) that shows each
// field VDP2 composes, the pad from the keyboard and a gamepad, the pace,
// and PNG files.
//
// Two threads. The game's (the Saturn) ends every field at VBlank-IN with a FieldPacket (vdp2_gpu.h), handed
// over as soon as it is ready, some ms before its time; then it waits for that time, so the game runs at the
// Saturn's speed. Time stays virtual (a run with the same pad is the same run); a host that falls behind by
// more than 100 ms is not made to catch up. --realtime takes the host's clock itself instead. The window's
// (the program's first: SDL wants it) shows each field as 1 to 4 pictures, as many as the display has room for,
// each with everything part of the way to its place (glide.cpp), scaled to a 4:3 picture as large as the
// window allows; for a PAL disc the screen is 256 lines tall, and a 224-line picture sits in the middle of it.
//
// The pad (port 1, a standard Saturn pad; smpc.cpp):
//   keyboard  arrows, Enter START, Z X C = A B C, A S D = X Y Z, Q W = L R
//   gamepad   d-pad or left stick, Start, south A, east B, right shoulder C,
//             west X, north Y, left shoulder Z, triggers L and R
// The Share button (SDL's "back") or Ctrl+M opens the comfort menu (comfort.cpp) and holds the game: its thread
// waits in host_submit, and the time held is added to every picture's after that. The game's own time does not
// notice: a recorded pad replays the same.
// F5 saves a state into the slot chosen in the menu.
// F6 switches the calm far ground of the world map (the mean under a pixel, vdp2_comp.h).
// F7 switches the soft camera, F8 steps through the still softening.
// F9 switches between the graphics card's picture (gpu.cpp) and the processor's.
// F10 switches the motion between the game's steps (glide.cpp).
// F12 saves the picture (out/shot-VBLANK.png); F11 or Alt+Enter switches
// fullscreen. Closing the window ends the run.
//
// Sound (sound.cpp) comes as it is made, in virtual time, into an SDL audio
// stream at 44 100 Hz: the window's pace keeps it level with the device.
// The stream starts 50 ms ahead; a chunk that would take it past 250 ms is
// dropped (the host's clock and the device's drift apart), and one that
// finds it empty (the host fell behind) is preceded by 50 ms of silence.
#include "saturn.h"
#include "sound.h"
#include "video.h"
#include "vdp2_gpu.h"
#include "comfort.h"
#include "state.h"
#include <SDL3/SDL.h>
#include <GL/glcorearb.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>

#define HOST_GL_FUNCS(X)                                                            \
    X(PFNGLCLEARPROC, glClear)                                                      \
    X(PFNGLCLEARCOLORPROC, glClearColor)                                            \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer)                                  \
    X(PFNGLCREATETEXTURESPROC, glCreateTextures)                                    \
    X(PFNGLDELETETEXTURESPROC, glDeleteTextures)                                    \
    X(PFNGLTEXTURESTORAGE2DPROC, glTextureStorage2D)                                \
    X(PFNGLTEXTURESUBIMAGE2DPROC, glTextureSubImage2D)                              \
    X(PFNGLPIXELSTOREIPROC, glPixelStorei)                                          \
    X(PFNGLCREATEFRAMEBUFFERSPROC, glCreateFramebuffers)                            \
    X(PFNGLNAMEDFRAMEBUFFERTEXTUREPROC, glNamedFramebufferTexture)                  \
    X(PFNGLBLITNAMEDFRAMEBUFFERPROC, glBlitNamedFramebuffer)
#define HOST_GL_DEFINE(T, n) static T n;
HOST_GL_FUNCS(HOST_GL_DEFINE)
#undef HOST_GL_DEFINE

static SDL_Window* g_win;
static SDL_Gamepad* g_pad;
static GLuint g_tex, g_fbo, g_gpu_fbo;
static int g_tex_w, g_tex_h;
static std::atomic<uint16_t> g_buttons;          // the window's thread writes, the game's reads
static const Frame* g_last;
using Clock = std::chrono::steady_clock;
static Clock::time_point g_base;                // host time of virtual time 0
static bool g_paced;
static std::atomic<bool> g_quit;
static std::atomic<int> g_scale{4};              // output pixels for a game pixel
static int g_per_field = 1;                     // pictures shown for each field of the game
// the fields on their way from the game's thread to the window's, and the used ones on their way back
static std::mutex g_mu;
static std::condition_variable g_cv;
static std::deque<std::unique_ptr<FieldPacket>> g_ready_fields;
static std::vector<std::unique_ptr<FieldPacket>> g_free;
static uint64_t g_left_out, g_waited;
// the comfort menu holds the game (both under g_mu; the window's thread writes them)
static std::condition_variable g_hold_cv;
static bool g_hold;
static std::chrono::nanoseconds g_held{0};      // in all: a field due at T by the game's count is due at T + g_held

bool host_wants_frame() { return g_win != nullptr; }
uint16_t host_pad() { return g_buttons; }

bool host_open() {
    if (g_cfg.headless) return true;
    if (g_win) { g_base = Clock::now(); return true; }   // opened by main; the game starts now
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) { sat_note("SDL: %s", SDL_GetError()); return false; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 5);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    int s = std::max(1, g_cfg.scale);
    g_win = SDL_CreateWindow(std::getenv("SATURNKIT_TITLE") ? std::getenv("SATURNKIT_TITLE") : "saturnkit", 320 * s, 240 * s, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                             SDL_WINDOW_HIGH_PIXEL_DENSITY | (g_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
    if (!g_win) { sat_note("SDL: %s", SDL_GetError()); return false; }
    if (!SDL_GL_CreateContext(g_win)) { sat_note("SDL: no OpenGL 4.5 context: %s", SDL_GetError()); return false; }
    bool ok = true;
#define HOST_GL_LOAD(T, n)                                                          \
    n = reinterpret_cast<T>(SDL_GL_GetProcAddress(#n));                             \
    if (!n) { sat_note("OpenGL: no %s", #n); ok = false; }
    HOST_GL_FUNCS(HOST_GL_LOAD)
#undef HOST_GL_LOAD
    if (!ok) return false;
    bool vsync = SDL_GL_SetSwapInterval(1);
    int interval = 0;
    SDL_GL_GetSwapInterval(&interval);
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(g_win));
    const char* driver = SDL_GetCurrentVideoDriver();
    sat_note("window: %s, display %.2f Hz, vsync %s (interval %d)", driver ? driver : "?",
             mode ? mode->refresh_rate : 0.0f, vsync ? "on" : "REFUSED", interval);
    comfort_start(mode ? mode->refresh_rate : 60.0);
    g_per_field = comfort_pictures();
    sat_note("pictures: %d a second; motion between the game's steps %s (F10 switches)", g_per_field * 60, g_glide_on ? "ON" : "off");
    sat_note("soft camera %s (F7 switches), still softening %d%% (F8: 0, 30, 40, 50)", g_soft_camera ? "ON" : "off", (int)g_still_soften);
    vdp1_record_sprites(true);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glCreateFramebuffers(1, &g_fbo);
    glCreateFramebuffers(1, &g_gpu_fbo);
    gpu_open([](const char* n) { return reinterpret_cast<void*>(SDL_GL_GetProcAddress(n)); });
    g_base = Clock::now();
    g_paced = !g_cfg.realtime;
    return true;
}

// ---- sound ------------------------------------------------------------------------------------
static std::atomic<SDL_AudioStream*> g_audio;
static const int kLead = 2205, kMax = 11025;    // frames: 50 ms ahead, 250 ms at most
static int g_underruns, g_dropped;

static void audio_silence(int frames) {
    std::vector<int16_t> z((size_t)frames * 2);
    SDL_PutAudioStreamData(g_audio, z.data(), (int)(z.size() * sizeof(int16_t)));
}

bool host_audio_open() {
    if (!g_win) return false;
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, 44100};
    g_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!g_audio) { sat_note("SDL audio: %s (no sound)", SDL_GetError()); return false; }
    audio_silence(kLead);
    SDL_ResumeAudioStreamDevice(g_audio);
    return true;
}

void host_audio_push(const int16_t* lr, int frames) {
    int queued = SDL_GetAudioStreamQueued(g_audio) / 4;
    if (queued + frames > kMax) { ++g_dropped; return; }
    if (queued == 0) { ++g_underruns; audio_silence(kLead); }
    SDL_PutAudioStreamData(g_audio, lr, frames * 4);
}

// how evenly the pictures reached the window: the time from one swap to the next
static uint64_t g_shown, g_uneven, g_late;
static double g_longest_ms;
static Clock::time_point g_last_swap;
static bool g_resumed;                          // the menu was open since the last picture

static void count_picture() {
    Clock::time_point t = Clock::now();
    if (g_shown++ && !g_resumed) {
        double ms = std::chrono::duration<double, std::milli>(t - g_last_swap).count();
        double want = 16.68335 / g_per_field;
        if (std::fabs(ms - want) > 1.5) ++g_uneven;
        if (ms > want * 1.5 + 1) ++g_late;
        g_longest_ms = std::max(g_longest_ms, ms);
        // SATURNKIT_FRAME_CSV=FILE: every picture's time since the one before (the Plasma Test Runner)
        static FILE* csv = [] {
            const char* e = std::getenv("SATURNKIT_FRAME_CSV");
            FILE* f = e ? std::fopen(e, "w") : nullptr;
            if (f) std::fputs("picture,ms,wanted_ms\n", f);
            return f;
        }();
        if (csv) { std::fprintf(csv, "%llu,%.3f,%.3f\n", (unsigned long long)g_shown, ms, want); if (g_shown % 600 == 0) std::fflush(csv); }
    }
    g_last_swap = t;
    g_resumed = false;
}

void host_audio_report() {
    if (g_win) { gpu_report(); glide_report(); }
    std::fflush(nullptr);               // the timing file: the program ends with _Exit
    if (g_win) std::fprintf(stderr, "  pictures: %llu shown, %llu more than 1.5 ms uneven, %llu late (over %.1f ms), longest %.1f ms, %llu left out; %s\n",
                            (unsigned long long)g_shown, (unsigned long long)g_uneven, (unsigned long long)g_late, 16.68335 / g_per_field * 1.5 + 1, g_longest_ms,
                            (unsigned long long)g_left_out,
                            SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN ? "fullscreen at the end" : "in a window at the end");
    if (g_audio) std::fprintf(stderr, "  audio stream: %d times empty, %d chunks dropped\n", g_underruns, g_dropped);
}

// ---- the pad ----------------------------------------------------------------------------------
enum : uint16_t {
    B_RIGHT = 0x8000, B_LEFT = 0x4000, B_DOWN = 0x2000, B_UP = 0x1000, B_START = 0x0800, B_A = 0x0400,
    B_C = 0x0200, B_B = 0x0100, B_R = 0x0080, B_X = 0x0040, B_Y = 0x0020, B_Z = 0x0010, B_L = 0x0008,
};

static Clock::time_point g_hold_from;
static uint16_t g_mute;                         // held as the menu closed: the game sees them once they are pressed again
static bool g_menu_changed;                     // a setting: the held picture is drawn again
static int g_k;                                 // the pictures of the shown field that are done

static void menu_open() {
    comfort_open();
    g_buttons = 0;
    g_hold_from = Clock::now();
    if (!g_paced) return;                       // --realtime: the host's clock is the game's, nothing can be held
    { std::lock_guard<std::mutex> lk(g_mu); g_hold = true; }
    if (g_audio) SDL_PauseAudioStreamDevice(g_audio);
}

static void menu_closed(uint16_t pad) {
    g_mute = pad;
    g_menu_changed = false;
    const int n = comfort_pictures();
    if (n != g_per_field) {
        g_k = g_per_field = n;                  // the shown field is done; the next is shown at the new rate
        sat_note("pictures: %d a second", n * 60);
    }
    g_resumed = true;
    const Clock::duration open = Clock::now() - g_hold_from;
    if (g_paced) {
        { std::lock_guard<std::mutex> lk(g_mu); g_held += open; g_hold = false; }
        g_hold_cv.notify_all();
        if (g_audio) SDL_ResumeAudioStreamDevice(g_audio);
    }
    sat_note("comfort menu: was open for %.1f s", std::chrono::duration<double>(open).count());
}

static void read_pad(bool menu_key) {
    uint16_t b = 0;
    const bool* k = SDL_GetKeyboardState(nullptr);
    bool alt = SDL_GetModState() & SDL_KMOD_ALT;
    static const struct { SDL_Scancode key; uint16_t bit; } kKeys[] = {
        {SDL_SCANCODE_RIGHT, B_RIGHT}, {SDL_SCANCODE_LEFT, B_LEFT}, {SDL_SCANCODE_DOWN, B_DOWN},
        {SDL_SCANCODE_UP, B_UP}, {SDL_SCANCODE_RETURN, B_START}, {SDL_SCANCODE_Z, B_A},
        {SDL_SCANCODE_X, B_B}, {SDL_SCANCODE_C, B_C}, {SDL_SCANCODE_A, B_X}, {SDL_SCANCODE_S, B_Y},
        {SDL_SCANCODE_D, B_Z}, {SDL_SCANCODE_Q, B_L}, {SDL_SCANCODE_W, B_R}};
    for (auto& m : kKeys)
        if (k[m.key] && !(alt && m.key == SDL_SCANCODE_RETURN)) b |= m.bit;
    if (g_pad) {
        static const struct { SDL_GamepadButton btn; uint16_t bit; } kButtons[] = {
            {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, B_RIGHT}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, B_LEFT},
            {SDL_GAMEPAD_BUTTON_DPAD_DOWN, B_DOWN}, {SDL_GAMEPAD_BUTTON_DPAD_UP, B_UP},
            {SDL_GAMEPAD_BUTTON_START, B_START}, {SDL_GAMEPAD_BUTTON_SOUTH, B_A},
            {SDL_GAMEPAD_BUTTON_EAST, B_B}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, B_C},
            {SDL_GAMEPAD_BUTTON_WEST, B_X}, {SDL_GAMEPAD_BUTTON_NORTH, B_Y},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, B_Z}};
        for (auto& m : kButtons)
            if (SDL_GetGamepadButton(g_pad, m.btn)) b |= m.bit;
        if (SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000) b |= B_L;
        if (SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000) b |= B_R;
        int x = SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (x > 16000) b |= B_RIGHT;
        if (x < -16000) b |= B_LEFT;
        if (y > 16000) b |= B_DOWN;
        if (y < -16000) b |= B_UP;
    }
    if ((b & (B_LEFT | B_RIGHT)) == (B_LEFT | B_RIGHT)) b &= (uint16_t)~(B_LEFT | B_RIGHT);   // not on a real pad
    if ((b & (B_UP | B_DOWN)) == (B_UP | B_DOWN)) b &= (uint16_t)~(B_UP | B_DOWN);
    if (comfort_is_open()) {
        if (menu_key) comfort_close();
        else if (comfort_nav(b, SDL_GetTicks())) g_menu_changed = true;
        if (comfort_is_open()) return;
        menu_closed(b);
    } else if (menu_key) { menu_open(); return; }
    g_mute &= b;
    g_buttons = b & (uint16_t)~g_mute;
}

static void save_shot() {
    if (!g_last) return;
    char name[64];
    std::snprintf(name, sizeof name, "/shot-%llu.png", (unsigned long long)sat_vblanks());
    write_png(g_cfg.out + name, *g_last);
    sat_note("picture saved: %s%s", g_cfg.out.c_str(), name);
}

static void events() {
    bool menu_key = false;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
            { std::lock_guard<std::mutex> lk(g_mu); g_quit = true; }   // the game's thread ends the run
            g_hold_cv.notify_all();
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!g_pad) {
                g_pad = SDL_OpenGamepad(e.gdevice.which);
                if (g_pad) sat_note("gamepad: %s", SDL_GetGamepadName(g_pad));
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (g_pad && SDL_GetGamepadID(g_pad) == e.gdevice.which) { SDL_CloseGamepad(g_pad); g_pad = nullptr; }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            if (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) menu_key = true;
            break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.repeat) break;
            if (e.key.scancode == SDL_SCANCODE_M && (e.key.mod & SDL_KMOD_CTRL)) menu_key = true;
            if (e.key.scancode == SDL_SCANCODE_ESCAPE && comfort_is_open()) menu_key = true;
            if (e.key.scancode == SDL_SCANCODE_F5 && !comfort_is_open()) comfort_quick_save();
            if (e.key.scancode == SDL_SCANCODE_F12) save_shot();
            if (e.key.scancode == SDL_SCANCODE_F6) {
                g_calm_map = !g_calm_map;
                sat_note("calm far ground on the map %s", g_calm_map ? "ON" : "off");
            }
            if (e.key.scancode == SDL_SCANCODE_F9) {
                g_gpu_on = !g_gpu_on;
                sat_note("graphics card picture %s", g_gpu_on ? "ON" : "off");
            }
            if (e.key.scancode == SDL_SCANCODE_F7) {
                g_soft_camera = !g_soft_camera;
                sat_note("soft camera %s", g_soft_camera ? "ON" : "off");
            }
            if (e.key.scancode == SDL_SCANCODE_F8) {
                const int now = g_still_soften;
                g_still_soften = now < 30 ? 30 : now < 40 ? 40 : now < 50 ? 50 : 0;
                sat_note("still softening %d%%", (int)g_still_soften);
            }
            if (e.key.scancode == SDL_SCANCODE_F10) {
                g_glide_on = !g_glide_on;
                sat_note("motion between the game's steps %s", g_glide_on ? "ON" : "off");
            }
            if (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))
                SDL_SetWindowFullscreen(g_win, !(SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN));
            if (comfort_is_open()) comfort_sync();
            break;
        }
    }
    read_pad(menu_key);
}

// ---- the window's thread ------------------------------------------------------------------------
static void show(const FieldPacket& p, bool card) {
    const Frame& f = p.ref;
    if (!f.w || !f.h) return;
    if (!card) {
        if (f.w != g_tex_w || f.h != g_tex_h) {
            if (g_tex) glDeleteTextures(1, &g_tex);
            glCreateTextures(GL_TEXTURE_2D, 1, &g_tex);
            glTextureStorage2D(g_tex, 1, GL_RGBA8, f.w, f.h);
            glNamedFramebufferTexture(g_fbo, GL_COLOR_ATTACHMENT0, g_tex, 0);
            g_tex_w = f.w;
            g_tex_h = f.h;
        }
        glTextureSubImage2D(g_tex, 0, 0, 0, f.w, f.h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, f.px.data());
    } else glNamedFramebufferTexture(g_gpu_fbo, GL_COLOR_ATTACHMENT0, gpu_texture(), 0);
    int ww = 0, wh = 0;
    SDL_GetWindowSizeInPixels(g_win, &ww, &wh);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // the TV's 4:3 screen, as large as the window allows, centred; a PAL TV
    // shows 256 lines, and a 224-line picture has a border above and below
    int sw = ww, sh = ww * 3 / 4;
    if (sh > wh) { sh = wh; sw = wh * 4 / 3; }
    int tv_lines = bios_pal() ? std::max(256, f.h) : f.h;
    int ph = sh * f.h / tv_lines;
    int dx = (ww - sw) / 2, dy = (wh - ph) / 2, k = card ? p.scale : 1;
    glBlitNamedFramebuffer(card ? g_gpu_fbo : g_fbo, 0, 0, 0, f.w * k, f.h * k, dx, dy + ph, dx + sw, dy, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    // the first whole size that fills the window, for the fields to come
    g_scale = std::clamp(std::max((sh + f.h - 1) / f.h, (sw + f.w - 1) / f.w), 1, 8);
}

// over the picture just put into the window: the menu's panel in the middle, a line at the bottom
struct Over { GLuint tex = 0, fbo = 0; int w = 0, h = 0; uint32_t drawn = 0; };
static void show_over(Over& o, const uint32_t* px, int w, int h, uint32_t version, bool middle) {
    if (o.w != w || o.h != h) {
        if (o.tex) glDeleteTextures(1, &o.tex);
        else glCreateFramebuffers(1, &o.fbo);
        glCreateTextures(GL_TEXTURE_2D, 1, &o.tex);
        glTextureStorage2D(o.tex, 1, GL_RGBA8, w, h);
        glNamedFramebufferTexture(o.fbo, GL_COLOR_ATTACHMENT0, o.tex, 0);
        o.w = w; o.h = h; o.drawn = version - 1;
    }
    if (o.drawn != version) glTextureSubImage2D(o.tex, 0, 0, 0, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, px);
    o.drawn = version;
    int ww = 0, wh = 0;
    SDL_GetWindowSizeInPixels(g_win, &ww, &wh);
    const int sh = std::min(wh, ww * 3 / 4), k = std::max(1, sh * 3 / 1000);     // whole sizes: even letters
    const int x = (ww - w * k) / 2, y = middle ? (wh - h * k) / 2 : (wh - sh) / 2 + sh / 16;
    glBlitNamedFramebuffer(o.fbo, 0, 0, 0, w, h, x, y + h * k, x + w * k, y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
}
static void show_panel() {
    static Over o;
    int w, h;
    uint32_t version;
    const uint32_t* px = comfort_panel(&w, &h, &version);
    show_over(o, px, w, h, version, true);
}
static void show_note() {
    static Over o;
    int w, h;
    uint32_t version;
    if (const uint32_t* px = comfort_note(SDL_GetTicks(), &w, &h, &version)) show_over(o, px, w, h, version, false);
}

void host_loop() {
    const auto field = std::chrono::nanoseconds(16683350);
    using Packet = std::unique_ptr<FieldPacket>;
    Packet cur, next;
    bool cur_card = false, next_card = false, next_here = false;   // shown by the card; next: received
    int& k = g_k;                               // the pictures of cur shown so far
    for (;;) {
        events();
        if (cur && g_paced && comfort_is_open()) {      // the game is held: the same picture, the panel over it
            if (g_menu_changed && cur_card && k > 0) {
                cur->soften0 = cur->soften1 = (float)g_still_soften / 100.0f;   // seen at once
                gpu_draw(*cur, (float)k / (float)g_per_field);
            }
            g_menu_changed = false;
            show(*cur, cur_card);
            show_panel();
            SDL_GL_SwapWindow(g_win);
            SDL_Delay(8);
            continue;
        }
        if (!next) {
            std::unique_lock<std::mutex> lk(g_mu);
            // with pictures of cur left to show there is no need to wait
            if (g_ready_fields.empty() && (!cur || k >= g_per_field)) g_cv.wait_for(lk, std::chrono::milliseconds(cur ? 4 : 20));
            if (!g_ready_fields.empty()) { next = std::move(g_ready_fields.front()); g_ready_fields.pop_front(); }
        }
        if (next && !next_here) { next_card = gpu_receive(*next); next_here = true; }
        if (next && (!cur || k >= g_per_field || next->due + g_held <= Clock::now())) {
            if (cur) { std::lock_guard<std::mutex> lk(g_mu); g_free.push_back(std::move(cur)); }
            cur = std::move(next);
            cur_card = next_card;
            next_here = false;
            g_last = &cur->ref;
            // come late: leave out the pictures whose time is over
            k = 0;
            while (k < g_per_field - 1 && cur->due + g_held + field * (k + 1) / g_per_field < Clock::now()) { ++k; ++g_left_out; }
        }
        if (!cur) continue;
        if (k >= g_per_field) { ++g_waited; continue; }      // the next field is not here yet: the last picture stays
        if (cur_card) gpu_draw(*cur, (float)(k + 1) / (float)g_per_field);
        show(*cur, cur_card);
        if (comfort_is_open()) show_panel();
        else show_note();
        Clock::time_point due = cur->due + g_held + field * k / g_per_field, t = Clock::now();
        if (due > t) SDL_DelayPrecise((Uint64)std::chrono::duration_cast<std::chrono::nanoseconds>(due - t).count());
        SDL_GL_SwapWindow(g_win);
        count_picture();
        ++k;
    }
}

// ---- the game's thread --------------------------------------------------------------------------
static std::chrono::nanoseconds wait_while_held() {
    std::unique_lock<std::mutex> lk(g_mu);
    g_hold_cv.wait(lk, [] { return !g_hold || g_quit; });
    return g_held;
}

void host_submit(const Frame& f, uint64_t now) {
    if (!g_win) return;
    const std::chrono::nanoseconds held = wait_while_held();
    if (g_quit) sat_stop("the window was closed");
    std::unique_ptr<FieldPacket> p;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_free.empty()) { p = std::move(g_free.back()); g_free.pop_back(); }
    }
    if (!p) p = std::make_unique<FieldPacket>();
    now -= sat_now() - sat_played();            // the player's time
    field_fill(*p, f, g_scale);
    Clock::time_point due = g_base + std::chrono::nanoseconds(now), t = Clock::now() - held;
    if (t > due + std::chrono::milliseconds(100)) { g_base += t - due; due = t; }   // behind: do not run to catch up
    p->due = due;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        while (g_ready_fields.size() > 3) { g_free.push_back(std::move(g_ready_fields.front())); g_ready_fields.pop_front(); }
        g_ready_fields.push_back(std::move(p));
    }
    g_cv.notify_one();
    while (g_paced && !g_quit) {                // until its time; again if the menu was opened meanwhile
        const Clock::time_point until = due + wait_while_held(), here = Clock::now();
        if (until <= here) break;
        SDL_DelayPrecise((Uint64)std::chrono::duration_cast<std::chrono::nanoseconds>(until - here).count());
    }
}

// A state was loaded (the game's thread): the next field is due as if the time had not jumped
void host_time_moved(uint64_t from, uint64_t to) { g_base += std::chrono::nanoseconds((int64_t)(from - to)); }

// ---- PNG, with stored (uncompressed) deflate blocks ---------------------------------------------
static uint32_t crc32(const uint8_t* p, size_t n, uint32_t c = 0xFFFFFFFFu) {
    for (size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return c;
}

void write_png(const std::string& path, const Frame& fr) {
    std::vector<uint8_t> raw;
    raw.reserve((size_t)(fr.w * 3 + 1) * fr.h);
    for (int y = 0; y < fr.h; ++y) {
        raw.push_back(0);
        for (int x = 0; x < fr.w; ++x) {
            uint32_t p = fr.px[(size_t)y * fr.w + x];
            raw.push_back((uint8_t)(p >> 16));
            raw.push_back((uint8_t)(p >> 8));
            raw.push_back((uint8_t)p);
        }
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (uint8_t c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw.size();) {
        size_t n = std::min<size_t>(65535, raw.size() - off);
        z.push_back(off + n == raw.size() ? 1 : 0);
        z.push_back((uint8_t)n); z.push_back((uint8_t)(n >> 8));
        z.push_back((uint8_t)~n); z.push_back((uint8_t)(~n >> 8));
        z.insert(z.end(), raw.begin() + (ptrdiff_t)off, raw.begin() + (ptrdiff_t)(off + n));
        off += n;
    }
    uint32_t ad = b << 16 | a;
    for (int i = 3; i >= 0; --i) z.push_back((uint8_t)(ad >> (8 * i)));
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { sat_note("cannot write %s", path.c_str()); return; }
    auto be = [&](uint32_t v) {
        uint8_t t[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
        std::fwrite(t, 1, 4, f);
    };
    auto chunk = [&](const char* type, const std::vector<uint8_t>& d) {
        be((uint32_t)d.size());
        std::vector<uint8_t> td(type, type + 4);
        td.insert(td.end(), d.begin(), d.end());
        std::fwrite(td.data(), 1, td.size(), f);
        be(crc32(td.data(), td.size()) ^ 0xFFFFFFFFu);
    };
    std::fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    std::vector<uint8_t> ihdr = {(uint8_t)(fr.w >> 24), (uint8_t)(fr.w >> 16), (uint8_t)(fr.w >> 8), (uint8_t)fr.w,
                                 (uint8_t)(fr.h >> 24), (uint8_t)(fr.h >> 16), (uint8_t)(fr.h >> 8), (uint8_t)fr.h,
                                 8, 2, 0, 0, 0};
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});
    std::fclose(f);
}
