// saturnkit runtime — the comfort menu: how the picture moves and looks, chosen with the pad.
//
// The Share button (SDL's "back") or Ctrl+M opens the panel; the game is held while it is open (host.cpp).
// Up and down choose a row, left, right or A change it, at once; B, START, Esc, Share or Ctrl+M close it.
// What is chosen is kept in DIR/comfort.ini (DIR: --out; saves/ for real play), one "Key = Value" a line.
//
// The rows set the switches the F-keys set (vdp2_gpu.h). An F-key is for trying things: it is shown here, but
// not kept. The environment (SATURNKIT_SCREEN=monitor|tv, _PPS, _CAMERA, _SOFTEN, _GLIDE) wins over the file for that run.
// Save states (state.cpp): DIR/state-1.sav to state-5.sav, saved and loaded with A; both close the menu, the game does it
// as it goes on. Before a load the game as it was goes to state-undo.sav: slot "undo" brings it back.
// Grey: the row does nothing as the others are set now, and the cursor steps over it.
#include "saturn.h"
#include "comfort.h"
#include "state.h"
#include "vdp2_gpu.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include <string>
#include <vector>

// "font8x8_basic" by Daniel Hepper, after the public domain VGA fonts: public domain. U+0020-U+007E, bit 0 = left.
static const uint8_t kFont[95][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, {0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00}, {0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, {0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00},
    {0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, {0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00}, {0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00},
    {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00}, {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, {0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06}, {0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00},
    {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00}, {0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00}, {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00},
    {0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00}, {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00}, {0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00},
    {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00}, {0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00},
    {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00}, {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00},
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06}, {0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00}, {0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00},
    {0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, {0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00}, {0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00},
    {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00}, {0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00},
    {0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, {0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00}, {0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00},
    {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00}, {0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00},
    {0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00}, {0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00},
    {0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00}, {0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00},
    {0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00}, {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00}, {0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00},
    {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00}, {0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00},
    {0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00}, {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, {0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00},
    {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00}, {0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00}, {0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00},
    {0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00}, {0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00}, {0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}, {0x0C,0x0C,0x18,0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x1E,0x30,0x3E,0x33,0x6E,0x00},
    {0x07,0x06,0x06,0x3E,0x66,0x66,0x3B,0x00}, {0x00,0x00,0x1E,0x33,0x03,0x33,0x1E,0x00}, {0x38,0x30,0x30,0x3E,0x33,0x33,0x6E,0x00},
    {0x00,0x00,0x1E,0x33,0x3F,0x03,0x1E,0x00}, {0x1C,0x36,0x06,0x0F,0x06,0x06,0x0F,0x00}, {0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x1F},
    {0x07,0x06,0x36,0x6E,0x66,0x66,0x67,0x00}, {0x0C,0x00,0x0E,0x0C,0x0C,0x0C,0x1E,0x00}, {0x30,0x00,0x30,0x30,0x30,0x33,0x33,0x1E},
    {0x07,0x06,0x66,0x36,0x1E,0x36,0x67,0x00}, {0x0E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, {0x00,0x00,0x33,0x7F,0x7F,0x6B,0x63,0x00},
    {0x00,0x00,0x1F,0x33,0x33,0x33,0x33,0x00}, {0x00,0x00,0x1E,0x33,0x33,0x33,0x1E,0x00}, {0x00,0x00,0x3B,0x66,0x66,0x3E,0x06,0x0F},
    {0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x78}, {0x00,0x00,0x3B,0x6E,0x66,0x06,0x0F,0x00}, {0x00,0x00,0x3E,0x03,0x1E,0x30,0x1F,0x00},
    {0x08,0x0C,0x3E,0x0C,0x0C,0x2C,0x18,0x00}, {0x00,0x00,0x33,0x33,0x33,0x33,0x6E,0x00}, {0x00,0x00,0x33,0x33,0x33,0x1E,0x0C,0x00},
    {0x00,0x00,0x63,0x6B,0x7F,0x7F,0x36,0x00}, {0x00,0x00,0x63,0x36,0x1C,0x36,0x63,0x00}, {0x00,0x00,0x33,0x33,0x33,0x3E,0x30,0x1F},
    {0x00,0x00,0x3F,0x19,0x0C,0x26,0x3F,0x00}, {0x38,0x0C,0x0C,0x07,0x0C,0x0C,0x38,0x00}, {0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00},
    {0x07,0x0C,0x0C,0x38,0x0C,0x0C,0x07,0x00}, {0x6E,0x3B,0x00,0x00,0x00,0x00,0x00,0x00},
};

enum { kW = 320, kH = 319 };
enum { SCREEN, PICTURES, CAMERA, SOFTEN, MOTION, BATTLE, HITS, FEW, SLOT, SAVE, LOAD, ROWS };
struct Row { const char *label, *key; int n; const char* names[6]; int usual; const char* help; };
static const Row kRows[ROWS] = {
    {"Screen", "Screen", 2, {"Monitor", "TV 60 Hz"}, 0, "TV: 60 pictures, no softening."},
    {"Pictures a second", "PicturesPerSecond", 3, {"60", "120", "240"}, 2, nullptr},
    {"Camera", "Camera", 2, {"Instant", "Soft"}, 1, "Soft: starts and stops gently."},
    {"Still softening", "StillSoftening", 4, {"Off", "30 %", "40 %", "50 %"}, 2, "Softer while nothing moves."},
    {"Smooth motion", "SmoothMotion", 2, {"Off", "On"}, 1, "Motion between the game's steps."},
    {"Battle speed", "BattleSpeed", 3, {"Normal", "2x", "3x"}, 1, "Battles only. The music stays normal."},
    {"Battle hits", "BattleHits", 2, {"Calm", "Original"}, 0, "Calm: no fast shaking when hit."},
    {"Random battles", "RandomBattles", 4, {"Normal", "Half", "A third", "None"}, 0, "Walk 2 or 3 times as far between."},
    {"State", "StateSlot", 6, {"1", "2", "3", "4", "5", "undo"}, 0, "undo: the game before the last load."},
    {"Save state", "", 0, {}, 0, "Not your crystal saves: they stay."},
    {"Load state", "", 0, {}, 0, "Back to the state chosen above."},
};
static const int kSoften[4] = {0, 30, 40, 50};

static int g_val[ROWS], g_kept[ROWS];            // as it is now; as the file has it
static int g_display = 4;                        // the pictures a field this display has room for
static int g_env_pictures;                       // SATURNKIT_PPS, until the row is changed
static bool g_open, g_primed, g_save_failed;
static int g_sel;
static uint16_t g_before;
static uint64_t g_repeat_at;
static uint32_t g_version;
static std::vector<uint32_t> g_px((size_t)kW * kH);

// ---- the switches ---------------------------------------------------------------------------------
int comfort_pictures() {
    if (g_env_pictures) return g_env_pictures;
    return g_val[SCREEN] ? 1 : std::min(g_display, 1 << g_val[PICTURES]);
}
static void apply(int row) {
    if (row == PICTURES || row == SCREEN) g_env_pictures = 0;
    if (row == CAMERA) g_soft_camera = g_val[CAMERA] != 0;
    if (row == SOFTEN || row == SCREEN) g_still_soften = g_val[SCREEN] ? 0 : kSoften[g_val[SOFTEN]];
    if (row == MOTION) g_glide_on = g_val[MOTION] != 0;
    if (row == FEW) g_few_battles = g_val[FEW] == 3 ? 9 : g_val[FEW] + 1;
    if (row == HITS) g_calm_hits = g_val[HITS] == 0;
    if (row == BATTLE) g_battle_speed = g_val[BATTLE] + 1;
}
static std::string slot_file(int slot) { return g_cfg.out + "/state-" + kRows[SLOT].names[slot] + ".sav"; }
static std::string slot_date(int slot) {
    struct stat st;
    if (stat(slot_file(slot).c_str(), &st)) return {};
    char t[32];
    std::strftime(t, sizeof t, "%b %d %H:%M", std::localtime(&st.st_mtime));
    return t;
}
static const char* idle(int row) {               // why the row does nothing now; nullptr: it does
    if (g_val[SCREEN] && (row == PICTURES || row == SOFTEN)) return "monitor only";
    if (!g_val[MOTION] && row == CAMERA) return "motion is off";
    if (row == SAVE && g_val[SLOT] == 5) return "made by itself";
    if (!g_val[MOTION] && row == HITS) return "motion is off";
    if (row == LOAD && slot_date(g_val[SLOT]).empty()) return "empty";
    return nullptr;
}

// ---- the file ---------------------------------------------------------------------------------------
static std::string file() { return g_cfg.out + "/comfort.ini"; }

static void load() {
    for (int i = 0; i < ROWS; ++i) g_kept[i] = kRows[i].usual;
    FILE* f = std::fopen(file().c_str(), "r");
    if (!f) return;
    char line[256];
    while (std::fgets(line, sizeof line, f)) {
        std::string s = line;
        size_t eq = s.find('=');
        if (s[0] == '#' || eq == std::string::npos) continue;
        auto trim = [](std::string t) {
            size_t a = t.find_first_not_of(" \t\r\n"), b = t.find_last_not_of(" \t\r\n");
            return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
        };
        std::string key = trim(s.substr(0, eq)), v = trim(s.substr(eq + 1));
        for (int i = 0; i < ROWS; ++i)
            for (int k = 0; k < kRows[i].n; ++k)
                if (key == kRows[i].key && v == kRows[i].names[k]) g_kept[i] = k;
    }
    std::fclose(f);
}
static bool save() {                              // beside it first: a full disk leaves the old file whole
    std::string tmp = file() + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return false;
    bool ok = std::fputs("# the comfort menu (Share or Ctrl+M in the game)\n", f) >= 0;
    for (int i = 0; i < ROWS; ++i) if (kRows[i].n) ok = std::fprintf(f, "%s = %s\n", kRows[i].key, kRows[i].names[g_kept[i]]) > 0 && ok;
    ok = std::fclose(f) == 0 && ok;
    if (ok) ok = std::rename(tmp.c_str(), file().c_str()) == 0;
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

void comfort_start(double display_hz) {
    g_display = std::clamp((int)std::lround(display_hz / 59.94), 1, 4);
    load();
    for (int i = 0; i < ROWS; ++i) g_val[i] = g_kept[i];
    if (const char* e = std::getenv("SATURNKIT_SCREEN")) g_val[SCREEN] = !std::strncmp(e, "tv", 2);
    for (int i = 0; i < ROWS; ++i) apply(i);
    std::string line;
    for (int i = 0; i < SLOT; ++i) line += std::string(i ? ", " : "") + kRows[i].key + " " + kRows[i].names[g_val[i]];
    sat_note("comfort menu (Share or Ctrl+M): %s", line.c_str());
    if (const char* e = std::getenv("SATURNKIT_PPS")) g_env_pictures = std::clamp((int)std::lround(std::atof(e) / 59.94), 1, 4);
    if (const char* e = std::getenv("SATURNKIT_CAMERA")) g_soft_camera = e[0] != '0';
    if (const char* e = std::getenv("SATURNKIT_SOFTEN")) g_still_soften = std::clamp(std::atoi(e), 0, 100);
    if (const char* e = std::getenv("SATURNKIT_GLIDE")) g_glide_on = e[0] != '0';
}

// ---- the panel ----------------------------------------------------------------------------------------
static std::vector<uint32_t>* g_to = &g_px;      // what is drawn into, and its size
static int g_tw = kW, g_th = kH;
static void fill(int x0, int y0, int w, int h, uint32_t c) {
    for (int y = std::max(0, y0); y < std::min(g_th, y0 + h); ++y)
        for (int x = std::max(0, x0); x < std::min(g_tw, x0 + w); ++x) (*g_to)[(size_t)y * g_tw + x] = c;
}
static void text(int x, int y, const std::string& s, uint32_t c, int size = 1) {
    for (char ch : s) {
        const uint8_t* g = kFont[ch >= 32 && ch < 127 ? ch - 32 : '?' - 32];
        for (int r = 0; r < 8; ++r)
            for (int b = 0; b < 8; ++b)
                if (g[r] >> b & 1) fill(x + b * size, y + r * size, size, size, c);
        x += 8 * size;
    }
}

static void draw() {
    const uint32_t kBack = 0xFF101828, kEdge = 0xFF6080C0, kBar = 0xFF2C3E6C, kText = 0xFFC8D0E0, kDim = 0xFF606878,
                   kUsual = 0xFF90E090, kOther = 0xFFFFD24D, kQuiet = 0xFF90A0C0;
    fill(0, 0, kW, kH, kEdge);
    fill(1, 1, kW - 2, kH - 2, kBack);
    text(12, 10, "Comfort", kText, 2);
    for (int i = 0; i < ROWS; ++i) {
        const int y = 38 + i * 19 + (i >= SLOT ? 8 : 0);
        const bool sel = i == g_sel;
        const char* why = idle(i);
        if (sel) fill(6, y - 5, kW - 12, 18, kBar);
        text(14, y, kRows[i].label, why ? kDim : sel ? 0xFFFFFFFF : kText);
        std::string v;
        if (why) v = why;
        else if (i == SLOT) v = kRows[i].names[g_val[i]] + (" " + slot_date(g_val[i]));
        else v = kRows[i].n ? kRows[i].names[g_val[i]] : "Cross";
        if (!why && sel && kRows[i].n) v = "< " + v + " >";
        else v = "  " + v;
        text(158, y, v, why ? kDim : g_val[i] == kRows[i].usual ? kUsual : kOther);
    }
    std::string help = kRows[g_sel].help ? kRows[g_sel].help : "This display has room for " + std::to_string(g_display * 60) + ".";
    text(14, 263, help, kText);
    if (g_save_failed) text(14, 275, "Could not save: this time only.", 0xFFFF6B6B);
    text(14, 289, "Up/Down choose, Left/Right change", kQuiet);
    text(14, 302, "Circle, Share or Ctrl+M closes", kQuiet);
    ++g_version;
}

// A line over the picture for a while, at the bottom (what came of a state)
static std::vector<uint32_t> g_note;
static int g_note_w;
static uint64_t g_note_until;
static uint32_t g_note_version;
const uint32_t* comfort_note(uint64_t ms, int* w, int* h, uint32_t* version) {
    const std::string s = state_news();
    if (!s.empty()) {
        g_note_w = std::min<int>(kW, (int)s.size() * 8 + 16);
        g_note.assign((size_t)g_note_w * 20, 0xFF101828);
        g_to = &g_note; g_tw = g_note_w; g_th = 20;
        text(8, 6, s, 0xFFC8D0E0);
        g_to = &g_px; g_tw = kW; g_th = kH;
        g_note_until = ms + 2000;
        ++g_note_version;
    }
    if (ms >= g_note_until) return nullptr;
    *w = g_note_w; *h = 20; *version = g_note_version;
    return g_note.data();
}
void comfort_quick_save() { state_ask(false, slot_file(g_val[SLOT] == 5 ? 0 : g_val[SLOT])); }

const uint32_t* comfort_panel(int* w, int* h, uint32_t* version) {
    *w = kW; *h = kH; *version = g_version;
    return g_px.data();
}

// ---- open, close, the pad --------------------------------------------------------------------------------
bool comfort_is_open() { return g_open; }

void comfort_sync() {
    g_val[CAMERA] = g_soft_camera;
    g_val[MOTION] = g_glide_on;
    if (!g_val[SCREEN])
        for (int k = 0; k < 4; ++k)
            if (kSoften[k] == g_still_soften) g_val[SOFTEN] = k;
    if (idle(g_sel)) g_sel = SCREEN;
    if (g_open) draw();
}
void comfort_open() {
    g_open = true;
    g_primed = g_save_failed = false;
    comfort_sync();
}
void comfort_close() { g_open = false; }

bool comfort_nav(uint16_t pad, uint64_t ms) {
    enum : uint16_t { RIGHT = 0x8000, LEFT = 0x4000, DOWN = 0x2000, UP = 0x1000, START = 0x0800, A = 0x0400, B = 0x0100 };
    if (!g_primed) { g_before = pad; g_primed = true; g_repeat_at = ms + 350; }   // what was held as it opened
    const uint16_t press = pad & (uint16_t)~g_before;
    g_before = pad;
    int move = press & UP ? -1 : press & DOWN ? 1 : 0;
    if (move) g_repeat_at = ms + 350;
    else if (pad & (UP | DOWN) && ms >= g_repeat_at) { move = pad & UP ? -1 : 1; g_repeat_at = ms + 110; }
    if (move) {
        do g_sel = (g_sel + ROWS + move) % ROWS; while (idle(g_sel));
        draw();
    }
    if (press & (B | START)) { comfort_close(); return false; }
    if ((g_sel == SAVE || g_sel == LOAD) && press & A) {
        state_ask(g_sel == LOAD, slot_file(g_val[SLOT]));
        comfort_close();
        return false;
    }
    if (!kRows[g_sel].n) return false;
    const int by = press & LEFT ? -1 : press & (RIGHT | A) ? 1 : 0;
    if (!by) return false;
    const Row& r = kRows[g_sel];
    g_kept[g_sel] = g_val[g_sel] = (g_val[g_sel] + r.n + by) % r.n;
    apply(g_sel);
    g_save_failed = !save();
    sat_note("comfort: %s = %s%s", r.key, r.names[g_val[g_sel]], g_save_failed ? " (NOT saved)" : "");
    draw();
    return true;
}
