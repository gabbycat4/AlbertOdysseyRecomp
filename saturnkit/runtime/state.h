// saturnkit runtime — save states (state.cpp): one function for each part of the machine, for writing and reading.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

struct StateIO {
    std::vector<uint8_t> b;
    size_t at = 0;
    bool load = false;
    uint32_t version = 0;                       // of the state being read or written
    const char* bad = nullptr;                  // loading: the part that does not fit
    void raw(void* p, size_t n) {
        if (!load) { b.insert(b.end(), (uint8_t*)p, (uint8_t*)p + n); return; }
        if (bad) return;
        if (at + n > b.size()) { bad = "the end"; return; }
        std::memcpy(p, b.data() + at, n);
        at += n;
    }
    template <class... T> void v(T&... x) {
        static_assert((std::is_trivially_copyable_v<T> && ...));
        static_assert(!(std::is_pointer_v<T> || ...));
        (raw(&x, sizeof x), ...);
    }
    template <class C> void seq(C& c) {         // a vector or deque of plain things
        static_assert(std::is_trivially_copyable_v<typename C::value_type>);
        uint32_t n = (uint32_t)c.size();
        v(n);
        if (bad) return;
        if (load && (size_t)n * sizeof(typename C::value_type) > b.size() - at) { bad = "a list"; return; }
        if (load) c.resize(n);
        for (auto& x : c) raw(&x, sizeof x);
    }
    void str(std::string& s) { std::vector<char> t(s.begin(), s.end()); seq(t); if (load) s.assign(t.begin(), t.end()); }
    void part(const char* name) {               // between the parts: a reader that lost its place notices
        char n[8] = {}, r[8] = {};
        std::strncpy(n, name, 8);
        std::memcpy(r, n, 8);
        raw(r, 8);
        if (!bad && std::memcmp(n, r, 8)) bad = name;
    }
};

// the parts, each beside what it saves
void machine_state(StateIO& s);                  // machine.cpp: time, the master SH-2 and its open calls, the modules
void modules_state(StateIO& s);                  // core.cpp
void mmio_state(StateIO& s);
void bios_state(StateIO& s);                     // not the in-game saves: a state never brings old ones back
void onchip_state(StateIO& s);
void scu_state(StateIO& s);
void scudsp_state(StateIO& s);
void smpc_state(StateIO& s);
void cd_state(StateIO& s);
void sound_state(StateIO& s);
void scsp_state(StateIO& s);
void vdp1_state(StateIO& s);
void video_state(StateIO& s);
extern "C" unsigned m68k_plain_size(void);       // m68k_state.c: the 68000 without its pointers
extern "C" void* m68k_plain(void);

void glide_forget();                             // what was shown before has nothing to do with what comes now
void host_time_moved(uint64_t from, uint64_t to);   // the game's time jumped: pictures go on from here
void smpc_state_loaded(const std::string& path);    // a new pad recording, with a copy of the state it starts from

// asked for from any thread; done by the game at the next place it can be (within a field or two)
void state_ask(bool load, const std::string& path);
std::string state_news();                        // what came of it, once; empty: nothing new
bool state_wanted();
void state_vblank(uint64_t n);                  // --load-state, --save-state
void state_at(struct SH2Context& c, uint32_t at);   // the master, at a loop, no interrupt running: do it
void state_apply();                              // after the host stack was thrown away: everything goes back
struct StateLoad {};                             // thrown by state_at
bool state_slave_waits();                        // machine.cpp: off, or where its boot leaves it
bool state_slave_boot();
int state_interrupt();
