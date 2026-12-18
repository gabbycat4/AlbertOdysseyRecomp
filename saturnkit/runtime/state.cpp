// saturnkit runtime — save states.
//
// The game's functions are C++ functions that call each other, so where the game is lies on the host's stack,
// which cannot go into a file. But they keep nothing there except their places: every register and all memory
// are in the context and the work RAMs. So a state is the memories and the chips, and the list of calls that are
// open (g_sh2_open, kept by SH2_ENTER / SH2_LEAVE), each as the guest address it returns to; the innermost
// function is at a loop's safe point (SH2_POLL_AT). Loading throws the host stack away, puts everything back and
// enters those functions again, outermost first, each at its place (emit.py: c.resume, sh2_resume).
//
// The places are the game's own addresses, not the program's: a state made by one build loads in the next, as
// long as the parts stay the same. Change a part: raise kVersion and read the old ones too (StateIO::version).
//
// Saved and loaded only at a loop of the master's with no interrupt running. The slave, if it runs, has to be where
// it waits for work; loading boots it again up to that place, then puts the state back over what the boot did. The in-game saves (backup.bin) are not part of a state.
// FILE: "SATSTATE", version, the size and crc32 of the rest, the rest.
#include "saturn.h"
#include "state.h"
#include <atomic>
#include <cstdio>
#include <mutex>
#include <utility>
#include <algorithm>

static const uint32_t kVersion = 2;                // 2: the player's time (machine.cpp); 1 is still read
static std::atomic<int> g_ask;                   // 0 nothing, 1 save, 2 load
static std::mutex g_mu;
static std::string g_path, g_news;
static StateIO g_loading;
static std::string g_loading_path;
static uint32_t g_at, g_next;                    // the innermost place; the open call entered last

bool state_wanted() { return g_ask != 0; }
void state_ask(bool load, const std::string& path) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_path = path;
    g_ask = load ? 2 : 1;
}
std::string state_news() {
    std::lock_guard<std::mutex> lk(g_mu);
    return std::exchange(g_news, std::string());
}
static void news(const std::string& s) {
    sat_note("state: %s", s.c_str());
    std::lock_guard<std::mutex> lk(g_mu);
    g_news = s;
}

static void all(StateIO& s) {
    s.part("time"); machine_state(s);
    s.part("modules"); modules_state(s);
    s.part("wram");
    s.raw(g_wram_l, 0x100000);
    s.raw(g_wram_h, 0x100000);
    s.part("at"); s.v(g_at);
    s.part("mmio"); mmio_state(s);
    s.part("bios"); bios_state(s);
    s.part("onchip"); onchip_state(s);
    s.part("scu"); scu_state(s);
    s.part("dsp"); scudsp_state(s);
    s.part("smpc"); smpc_state(s);
    s.part("cd"); cd_state(s);
    s.part("sound"); sound_state(s);
    s.part("scsp"); scsp_state(s);
    s.part("68000"); s.raw(m68k_plain(), m68k_plain_size());
    s.part("vdp1"); vdp1_state(s);
    s.part("video"); video_state(s);
    s.part("end");
}

static bool write_file(const std::string& path, const std::vector<uint8_t>& b) {
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    uint32_t h[3] = {kVersion, (uint32_t)b.size(), sh2_crc32(b.data(), b.size())};
    bool ok = std::fwrite("SATSTATE", 1, 8, f) == 8 && std::fwrite(h, 1, sizeof h, f) == sizeof h &&
              std::fwrite(b.data(), 1, b.size(), f) == b.size();
    ok = std::fclose(f) == 0 && ok;
    if (ok) {
        std::rename(path.c_str(), (path + ".before").c_str());   // the state it replaces, one back
        ok = std::rename(tmp.c_str(), path.c_str()) == 0;
    }
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

static const char* read_file(const std::string& path, std::vector<uint8_t>& b, uint32_t& version) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return "there is none";
    char m[8];
    uint32_t h[3] = {};
    const char* why = nullptr;
    if (std::fread(m, 1, 8, f) != 8 || std::memcmp(m, "SATSTATE", 8) || std::fread(h, 1, sizeof h, f) != sizeof h || h[1] > 64u << 20)
        why = "not a state";
    else if (h[0] < 1 || h[0] > kVersion) why = "made by another version";
    else {
        version = h[0];
        b.resize(h[1]);
        if (std::fread(b.data(), 1, b.size(), f) != b.size() || sh2_crc32(b.data(), b.size()) != h[2]) why = "damaged";
    }
    std::fclose(f);
    return why;
}

void state_at(SH2Context& c, uint32_t at) {
    const bool load = g_ask == 2;
    static int tries;
    if (state_interrupt() >= 0 || c.depth > SH2_OPEN || (!load && !state_slave_waits())) {
        if (++tries > 100000) { tries = 0; g_ask = 0; news("No state here, try again soon"); }
        return;
    }
    tries = 0;
    std::string path;
    { std::lock_guard<std::mutex> lk(g_mu); path = g_path; }
    g_ask = 0;
    if (!load) {
        StateIO s;
        s.version = kVersion;
        s.b.reserve(6u << 20);
        g_at = at;
        all(s);
        news(write_file(path, s.b) ? "State saved" : "State NOT saved: cannot write " + path);
        return;
    }
    g_loading = StateIO{};
    g_loading.load = true;
    if (const char* why = read_file(path, g_loading.b, g_loading.version)) { news(std::string("State not loaded: ") + why); return; }
    g_loading_path = path;
    if (state_slave_waits()) {                   // the game as it was, for a load that was not meant
        StateIO s;
        s.version = kVersion;
        g_at = at;
        all(s);
        write_file(g_cfg.out + "/state-undo.sav", s.b);
    }
    slave_off();                                 // what it was doing is thrown away too
    throw StateLoad{};
}

void state_vblank(uint64_t n) {
    if (n == 1 && !g_cfg.load_state.empty()) { state_ask(true, std::exchange(g_cfg.load_state, std::string())); return; }
    std::string& l = g_cfg.save_state;
    while (!l.empty() && g_cfg.load_state.empty()) {
        const size_t colon = l.find(':'), end = std::min(l.find(',', colon), l.size());
        if (colon == std::string::npos || std::stoull(l) > n) return;
        if (std::stoull(l) == n) state_ask(false, l.substr(colon + 1, end - colon - 1));
        l.erase(0, end + 1);
    }
}

static SH2Func place(uint32_t r) {
    SH2Func f = sh2_resume_lookup(r);
    if (!f) sat_fatal("state: this build has no place %08X", r);
    return f;
}

void state_apply() {
    const uint64_t from = sat_played();
    all(g_loading);
    if (!g_loading.bad && state_slave_boot()) { g_loading.at = 0; all(g_loading); }
    if (g_loading.bad) sat_fatal("state: %s does not fit", g_loading.bad);
    g_loading.b = {};
    g_next = 0;
    glide_forget();
    host_time_moved(from, sat_played());
    smpc_state_loaded(g_loading_path);
    news("State loaded");
    g_master.resume = g_master.depth ? g_sh2_open[0] : g_at | 1;
    place(g_master.resume)(g_master);
}

void sh2_resume(SH2Context& c) {
    ++g_next;
    c.resume = g_next < c.depth ? g_sh2_open[g_next] : g_at | 1;
    // depth is counted down as the calls return; every open one is entered before the first returns
    place(c.resume)(c);
}

void sh2_bad_resume(SH2Context& c) { sat_fatal("state: no place %08X in this function", c.resume); }
