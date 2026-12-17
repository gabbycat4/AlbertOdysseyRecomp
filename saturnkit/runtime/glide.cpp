// saturnkit runtime — the motion between the game's steps: where each thing on the screen is shown at the
// beginning and at the end of a field.
//
// Everything has a real place (the game's, whole pixels mostly) and a lag: shown place = real place + lag.
// When the game moves a thing by m, its lag takes -m, so that nothing jumps, and is then worked off over the
// P fields until the game's next step (P = 1 in towns, 2 where the game draws 30 frames a second: the fields
// between VDP1's last two frame changes). Steps that alternate (2, 1, 2, 1: a speed of 1.6 shown in whole
// pixels) are evened out: the thing then moves at the mean of its last steps, at most 1.25 pixels from its
// real place.
//
// The scroll screens each move by their own scroll. A sprite is matched with the one in the frame before that
// has the same colours and kind and is nearest. Where the ground is a plain scroll screen (NBG0: the towns),
// the sprite's own move is the one against the ground, so whatever stands on the ground stays on it exactly,
// and a sprite that has just come into view moves with the ground. Where the ground is drawn line by line (the
// map in perspective) sprites move on the screen. A move of more than 16 pixels is a cut: nothing glides.
#include "saturn.h"
#include "video.h"
#include "vdp2_gpu.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

std::atomic<bool> g_glide_on{true};
static const double kCut = 16, kEven = 1.01, kMaxLag = 1.25;

struct Axis {
    double lag = 0, from = 0;                    // shown - real: at the end of this field, at its beginning
    double steps[12] = {};                       // the last moves, newest first
    int n = 0, since = 99;                       // ... how many; fields since the last move
    bool even = false;
    double speed = 0;                            // pixels a field, when even

    double drift = 0;                            // how far it has gone since it last stood
    int roam = 0;                                // fields for which it counts as walking

    // A thing standing on ground that scrolls by parts of a pixel: the game puts it on the nearest whole pixel,
    // so against the ground it trembles by less than one. Shown standing. True: taken care of.
    bool stands(double m, bool parts) {
        if (roam > 0) { --roam; drift = 0; return false; }
        if (!parts && drift == 0) return false;
        drift += m;
        if (std::fabs(drift) > 1.05) { drift = 0; roam = 30; return false; }
        from = lag - m;
        lag = m != 0 ? from : from * 0.94;
        if (std::fabs(lag) < 1.0 / 256) lag = drift = 0;
        since = 99; n = 0; even = false;
        return true;
    }
    void field(double m, int P) {                // the game moved it by m (0: not)
        from = lag - m;
        since = m != 0 ? 0 : since + 1;
        if (m != 0 || since >= P) {              // a beat
            for (int i = 11; i > 0; --i) steps[i] = steps[i - 1];
            steps[0] = m;
            n = std::min(n + 1, 12);
            int k = 0;
            double sum = 0;
            // two beats without a move in a row were a rest: what came before does not count
            while (k < n && std::fabs(steps[k] - m) < kEven && !(m != 0 && steps[k] == 0 && k + 1 < n && steps[k + 1] == 0)) sum += steps[k++];
            even = k >= 3 && sum != 0;
            speed = even ? sum / k / P : 0;
        }
        if (even) lag = std::clamp((from + speed) * 0.94, -kMaxLag, kMaxLag);
        else {
            int left = std::max(1, P - since);
            lag = from * (left - 1) / left;
        }
        if (std::fabs(lag) < 1.0 / 256) lag = 0;
    }
};

struct Layer { bool valid = false; Axis x, y; double mx = 0, my = 0; };
struct Thing { Sprite1 s; Axis x, y; };
static Layer g_layer[4];
static std::vector<GLine> g_prev_lines;
static std::vector<GSetup> g_prev_setups;
static std::vector<Thing> g_things;
static SpriteFrame g_held;                      // the sprites of the field before
static uint64_t g_changes, g_change_field, g_fieldno;
static int g_gap = 1;
static std::vector<GLineR> g_rot_prev, g_rot_cur;
static int g_rot_since = 99;

static uint64_t g_fields, g_moving, g_refused, g_cuts, g_matched, g_new;
static const char* g_why[4];
static uint64_t g_why_n[4];

static void refused(const char* why) {
    ++g_refused;
    for (int i = 0; i < 4; ++i) {
        if (!g_why[i]) g_why[i] = why;
        if (g_why[i] == why) { ++g_why_n[i]; return; }
    }
}

static int wrap(int d, int size) { d %= size; return d >= size / 2 ? d - size : d < -size / 2 ? d + size : d; }

// the move of a scroll screen since the field before, if all its lines made the same
static bool layer_move(const GField& f, int n, double& mx, double& my) {
    const GChr &c = f.setups[0].chr[n], &o = g_prev_setups[0].chr[n];
    if (!c.on || !o.on || c.bitmap != o.bitmap || c.lined != o.lined || c.plane_w != o.plane_w || c.plane_h != o.plane_h) return false;
    int sw = (c.bitmap ? c.bm_w : c.plane_w * 1024) * 256, sh = (c.bitmap ? c.bm_h : c.plane_h * 1024) * 256;
    int dx = 0, dy = 0;
    for (size_t y = 0; y < f.lines.size(); ++y) {
        const GLineN &a = g_prev_lines[y].n[n], &b = f.lines[y].n[n];
        if (a.dx != b.dx) return false;
        int x = wrap(b.bx - a.bx, sw), v = wrap(b.by - a.by, sh);
        if (y == 0) { dx = x; dy = v; }
        else if (x != dx || v != dy) return false;
    }
    mx = dx / 256.0; my = dy / 256.0;
    return std::fabs(mx) <= kCut && std::fabs(my) <= kCut;
}

static bool same_rot(const std::vector<GLineR>& a, const std::vector<GLineR>& b) {
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].xsp != b[i].xsp || a[i].ysp != b[i].ysp || a[i].xp != b[i].xp || a[i].yp != b[i].yp) return false;
    return true;
}

static void rotation(FieldPacket& p) {
    const GSetup& s = p.show.setups[0];
    p.rot_from.clear();
    p.rot_u0 = p.rot_u1 = 1;
    std::vector<GLineR> now;
    if (s.rbg_on) {
        now.reserve(p.show.lines.size() * 2);
        for (const GLine& l : p.show.lines) { now.push_back(l.r[0]); now.push_back(l.r[1]); }
    }
    if (now.empty() || now.size() != g_rot_cur.size()) { g_rot_cur = std::move(now); g_rot_prev.clear(); g_rot_since = 99; return; }
    if (!same_rot(now, g_rot_cur)) {
        g_rot_prev = g_rot_cur;
        g_rot_cur = std::move(now);
        g_rot_since = 0;
        for (size_t i = 0; i < g_rot_cur.size(); ++i)        // a cut, or the map's edge
            if (std::abs(g_rot_cur[i].xp - g_rot_prev[i].xp) > 64 * 1024 || std::abs(g_rot_cur[i].yp - g_rot_prev[i].yp) > 64 * 1024) { g_rot_prev.clear(); break; }
    } else ++g_rot_since;
    if (g_rot_prev.size() != g_rot_cur.size() || g_rot_since >= g_gap) return;
    p.rot_from = g_rot_prev;
    p.rot_u0 = (float)g_rot_since / (float)g_gap;
    p.rot_u1 = (float)(g_rot_since + 1) / (float)g_gap;
    p.moves = true;
}

// the sprites one by one, as the game has them, give VDP1's picture: nothing is lost by showing them so
static bool sprites_give(const FieldPacket& p, const SpriteFrame& f) {
    static std::vector<uint16_t> t;
    t.assign(512 * 256, 0);
    for (const Sprite1& s : f.s) {
        int x0 = std::max(s.x, s.cx0), x1 = std::min(s.x + s.w - 1, s.cx1), y0 = std::max(s.y, s.cy0), y1 = std::min(s.y + s.h - 1, s.cy1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                uint16_t v = f.px[s.off + (size_t)(y - s.y) * s.bw + (size_t)(x - s.x)];
                if (v && !(s.mesh && ((x ^ y) & 1))) t[(size_t)y * 512 + x] = v;
            }
    }
    for (int y = 0; y < p.ref.h; ++y)
        if (!std::equal(&t[(size_t)y * 512], &t[(size_t)y * 512] + p.ref.w, &p.fb[(size_t)y * 512])) return false;
    return true;
}

static void forget() {
    for (Layer& l : g_layer) l = Layer{};
    g_things.clear();
    g_held.clear();
    g_prev_lines.clear();
    g_rot_cur.clear(); g_rot_prev.clear();
}

static void match(const SpriteFrame& f, bool ground, double camx, double camy, int P) {
    auto part = [](double v) { return std::fabs(v - std::round(v)) > 0.01; };
    const bool px = ground && part(camx), py = ground && part(camy);
    std::vector<Thing> now(f.s.size());
    std::vector<bool> used(g_things.size(), false);
    // nearest first: every pair that could be the same thing, by distance
    struct Pair { double d; size_t i, k; };
    std::vector<Pair> pairs;
    auto foot = [](const Sprite1& s, double& x, double& y) { x = s.x + s.w / 2.0; y = s.y + s.h; };
    for (size_t i = 0; i < f.s.size(); ++i)
        for (size_t k = 0; k < g_things.size(); ++k) {
            const Sprite1 &a = g_things[k].s, &b = f.s[i];
            if (a.colr != b.colr || a.pmod != b.pmod || std::abs(a.w - b.w) > 16 || std::abs(a.h - b.h) > 16) continue;
            double ax, ay, bx, by;
            foot(a, ax, ay); foot(b, bx, by);
            double d = std::max(std::fabs(bx - ax + camx), std::fabs(by - ay + camy));
            if (d <= kCut) pairs.push_back({d + (a.srca != b.srca ? 2.0 : 0.0) + std::fabs((double)i - (double)k) * 0.01, i, k});
        }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.d < b.d; });
    std::vector<int> of(f.s.size(), -1);
    for (const Pair& q : pairs)
        if (of[q.i] < 0 && !used[q.k]) { of[q.i] = (int)q.k; used[q.k] = true; }
    for (size_t i = 0; i < f.s.size(); ++i) {
        Thing& t = now[i];
        if (of[i] >= 0) {
            const Thing& o = g_things[(size_t)of[i]];
            t.x = o.x; t.y = o.y;
            const Sprite1 &a = o.s, &b = f.s[i];
            // the left and the lower edge: these stay put when the drawing changes its size by a pixel
            double mx = b.x - a.x + camx, my = (b.y + b.h) - (a.y + a.h) + camy;
            // another drawing with other margins (turning round): not a move; go on as before
            if (std::abs(a.w - b.w) >= 4 && std::fabs(mx - t.x.steps[0]) > 2.5) mx = t.x.since <= P ? t.x.steps[0] : 0;
            if (std::abs(a.h - b.h) >= 4 && std::fabs(my - t.y.steps[0]) > 2.5) my = t.y.since <= P ? t.y.steps[0] : 0;
            if (!ground || !t.x.stands(mx, px)) t.x.field(mx, P);
            if (!ground || !t.y.stands(my, py)) t.y.field(my, P);
            ++g_matched;
        } else ++g_new;
        t.s = f.s[i];
    }
    g_things = std::move(now);
}

void glide_field(FieldPacket& p, const SpriteFrame& sprites, uint64_t changes) {
    ++g_fieldno;
    if (changes != g_changes) {
        g_gap = (int)std::clamp<uint64_t>(g_fieldno - g_change_field, 1, 4);
        g_changes = changes;
        g_change_field = g_fieldno;
    }
    p.moves = false;
    p.rot_from.clear();
    for (auto& n : p.nbg) std::fill(n, n + 4, 0.0f);
    p.spr.clear();
    p.spr_ok = !sprites.why && sprites_give(p, sprites);
    if (!p.check.on || !g_glide_on) { forget(); return; }
    ++g_fields;
    if (!p.spr_ok) { refused(sprites.why ? sprites.why : "the sprites do not add up"); forget(); return; }
    int P = g_gap;
    bool first = g_prev_lines.size() != p.check.lines.size();
    for (int n = 0; n < 4; ++n) {
        Layer& l = g_layer[n];
        double mx = 0, my = 0;
        bool ok = !first && layer_move(p.check, n, mx, my);
        if (!ok) { if (l.valid && p.check.setups[0].chr[n].on) ++g_cuts; l = Layer{}; l.valid = p.check.setups[0].chr[n].on; continue; }
        l.valid = true;
        l.mx = mx; l.my = my;
        l.x.field(mx, P); l.y.field(my, P);
        p.nbg[n][0] = (float)l.x.from; p.nbg[n][1] = (float)l.y.from;
        p.nbg[n][2] = (float)l.x.lag; p.nbg[n][3] = (float)l.y.lag;
        p.moves |= l.x.from != 0 || l.y.from != 0 || l.x.lag != 0 || l.y.lag != 0;
    }
    const GChr& g = p.check.setups[0].chr[0];
    bool ground = g.on && !g.lined && !g.bitmap;
    const Layer& cam = g_layer[0];
    // In the towns VDP1's picture is one field ahead of the ground: at every start and stop a door (a sprite)
    // leaves its wall for a field. There the sprites of the field before go with this field's ground.
    static bool late;
    const bool hold = ground && g_gap == 1 && !g_held.s.empty();
    if (hold != late) { late = hold; g_things.clear(); }
    const SpriteFrame& seen = hold ? g_held : sprites;
    match(seen, ground, ground ? cam.mx : 0, ground ? cam.my : 0, P);
    for (const Thing& t : g_things) {
        GSprite s{};
        double cx0 = ground ? cam.x.from : 0, cy0 = ground ? cam.y.from : 0, cx1 = ground ? cam.x.lag : 0, cy1 = ground ? cam.y.lag : 0;
        s.a[0] = (float)(t.s.x + t.x.from - cx0); s.a[1] = (float)(t.s.y + t.y.from - cy0);
        s.b[0] = (float)(t.s.x + t.x.lag - cx1);  s.b[1] = (float)(t.s.y + t.y.lag - cy1);
        s.a[2] = s.b[2] = (float)t.s.w; s.a[3] = s.b[3] = (float)t.s.h;
        s.bw = t.s.bw; s.bh = t.s.bh; s.off = (int)t.s.off; s.mesh = t.s.mesh;
        s.cx0 = t.s.cx0; s.cy0 = t.s.cy0; s.cx1 = t.s.cx1; s.cy1 = t.s.cy1;
        p.moves |= s.a[0] != t.s.x || s.a[1] != t.s.y || s.b[0] != t.s.x || s.b[1] != t.s.y;
        p.spr.push_back(s);
    }
    p.spr_px = seen.px;
    if (p.spr_px.empty()) p.spr_px.push_back(0);
    g_held = sprites;
    rotation(p);
    if (p.moves) ++g_moving;
    g_prev_lines = p.check.lines;
    g_prev_setups = p.check.setups;
}

// Everything the window's thread needs of the field vdp2_compose has just composed into ref.
void field_fill(FieldPacket& p, const Frame& ref, int scale) {
    p.vblank = sat_vblanks();
    p.ref = ref;
    p.scale = scale;
    vdp2_gpu_build(p.check, 1, false);
    p.gpu = p.check.on && p.check.w == ref.w && p.check.h == ref.h;
    p.fb.assign(vdp1_display(), vdp1_display() + 512 * 256);
    if (p.gpu) {
        vdp2_gpu_build(p.show, scale, true);
        p.vram.assign(g_vdp2_vram, g_vdp2_vram + sizeof g_vdp2_vram);
        // as tools/gpu/vdp2_bench reads it, after the video RAM and before VDP1's picture
        p.raw.assign(g_vdp2_cram, g_vdp2_cram + sizeof g_vdp2_cram);
        p.raw.insert(p.raw.end(), g_vdp2_regs, g_vdp2_regs + 0x200);
        p.raw.insert(p.raw.end(), video_field_regs(), video_field_regs() + 0x200);
    }
    glide_field(p, vdp1_sprites(), vdp1_frame_changes());
}

void glide_report() {
    if (!g_fields) return;
    std::fprintf(stderr, "  glide: %llu fields, %llu with something moving, %llu shown plainly", (unsigned long long)g_fields,
                 (unsigned long long)g_moving, (unsigned long long)g_refused);
    for (int i = 0; i < 4 && g_why[i]; ++i) std::fprintf(stderr, "%s%s %llu", i ? ", " : " (", g_why[i], (unsigned long long)g_why_n[i]);
    std::fprintf(stderr, "%s; %llu cuts; sprites: %llu followed, %llu new\n", g_why[0] ? ")" : "", (unsigned long long)g_cuts,
                 (unsigned long long)g_matched, (unsigned long long)g_new);
}
