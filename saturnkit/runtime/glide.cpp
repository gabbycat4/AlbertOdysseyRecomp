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
//
// The soft camera: the ground's motion, evened like this, is followed by a camera that speeds up and slows down by a
// little every field (it trails by up to 12 pixels while walking, and glides out when the walk ends); it comes from
// Final Fantasy Mystic Quest and Final Fantasy II. Everything on the ground goes with it: the other scroll screens by
// their own motion, the sprites, and on the map in perspective the sprites through the ground's own tilt.
#include "saturn.h"
#include "video.h"
#include "vdp2_gpu.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

std::atomic<bool> g_glide_on{true};
static const double kStep = 16, kEven = 1.01, kMaxLag = 1.75;

static double g_cut = kStep;                       // faster battles: a picture is 2 or 3 of the game's fields

// Battles: whoever is hit is thrown 8 pixels to and fro, the other way every field, for half a second. Shown as it is
// that is a smear (or two of them at once). Calm: shown in the middle of the two places, swaying a little.
std::atomic<bool> g_calm_hits{true};
static uint64_t g_fieldno;
static double sway() { return 1.5 * std::sin((double)g_fieldno * 6.2831853 / 10); }

struct Axis {
    double lag = 0, from = 0;                    // shown - real: at the end of this field, at its beginning
    double steps[12] = {};                       // the last moves, newest first
    int n = 0, since = 99;                       // ... how many; fields since the last move
    bool even = false, alike = false;            // ... the steps make one even speed; they are all the same
    double speed = 0;                            // pixels a field, when even

    double drift = 0;                            // how far it has gone since it last stood
    int roam = 0;                                // fields for which it counts as walking

    double throw_ = 0;                           // the last move
    bool wide = false;
    int swings = 0, rest = 99, after = 0;        // moves in a row that undo the one before; fields since a move; easing out

    // True: shaken to and fro, and taken care of
    bool shaken(double m) {
        if (m != 0) {
            // the swings may differ: a monster trembles while it is pushed away (6 back, 2 forward, 5 back, 3 forward)
            const bool back = std::fabs(m) >= 2 && std::fabs(throw_) >= 2 && m * throw_ < 0 && rest <= 2;
            swings = back ? swings + 1 : 0;
            // one turn alone can be a thing going back the way it came; a wide one of equal size is not waited for
            wide = std::fabs(m) >= 4 && std::fabs(m + throw_) <= 0.25 * std::fabs(m);
            throw_ = m;
            rest = 0;
        } else if (++rest > 3) swings = 0;
        if (!(swings >= 2 || (swings == 1 && wide)) || !g_calm_hits) {
            if (after > 0) --after;
            return false;
        }
        after = 8;
        from = lag - m;
        const double middle = -throw_ / 2 + sway();
        lag = from + std::clamp(middle - from, -1.75, 1.75);
        since = 0; n = 0; even = false;
        return true;
    }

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
    // the game moved it by m (0: not); most: how fast a single hop may be worked off, pixels a field
    void field(double m, int P, double most = 1e9) {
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
            alike = even;
            for (int i = 1; i < k; ++i) alike = alike && std::fabs(steps[i] - steps[0]) < 0.02;
        }
        if (even) {
            // trailing a little and never ahead, so that a stop needs no way back; steps that are all alike need none of it
            const double dir = speed > 0 ? 1 : -1, rest = alike ? 0 : -0.75 * dir, l = from + speed;
            lag = dir * std::clamp(dir * (l + (rest - l) * 0.06), -kMaxLag, 0.0);
        }
        else {
            int left = std::max(1, P - since);
            lag = from - std::clamp(from / left, -most, most);
        }
        if (std::fabs(lag) < 1.0 / 256) lag = 0;
    }
};

std::atomic<bool> g_soft_camera{true};
std::atomic<int> g_still_soften{40};

struct Soft {
    static constexpr double kMax = 12;           // pixels it may trail
    double lag[2] = {}, from[2] = {}, v[2] = {}; // shown - real at the end and the beginning of the field; the shown speed
    double run = 0;

    // the ground went on by m (evened); walking: the game itself made a step not long ago
    void field(double mx, double my, bool walking) {
        const double m[2] = {mx, my};
        from[0] = lag[0]; from[1] = lag[1];
        if (!g_soft_camera) {
            for (int a = 0; a < 2; ++a) { lag[a] *= 0.9; v[a] = 0; if (std::fabs(lag[a]) < 0.05) lag[a] = 0; }
            return;
        }
        // How fast the speed may change (pixels a field, every field). Fast walking: more, so as to be there before
        // the limit. The walk's own value is kept for the way out: braking with less would run past the end.
        const double w = std::max(std::fabs(mx), std::fabs(my)), slow = 1.0 / 16;
        if (walking && w > 0) run = std::max(slow, w * w / (2 * (kMax - 1) - w));
        else if (v[0] == 0 && v[1] == 0) run = slow;
        const double A = std::max(run, slow);
        for (int a = 0; a < 2; ++a) {
            const double lag0 = lag[a] - m[a], err = -lag0;
            // the speed from which whole fields of braking end exactly there
            double want = std::copysign(A * (std::sqrt(1 + 8 * std::fabs(err) / A) - 1) / 2, err);
            const double most = want * v[a] < 0 ? 4 * A : A;
            double nv = v[a] + std::clamp(want - v[a], -most, most);
            if (nv * err > 0 && std::fabs(nv) > std::fabs(err)) nv = err;        // never past it
            if (std::fabs(err) < 1.0 / 64) nv = err;
            v[a] = nv;
            lag[a] = std::clamp(lag0 + nv, -kMax, kMax);
            if (std::fabs(lag[a]) < 1.0 / 256) lag[a] = 0;
        }
    }
};

struct Layer { bool valid = false; Axis x, y; double mx = 0, my = 0; Soft cam; };
struct Thing {
    Sprite1 s;
    Axis x, y;
    double rx = 0, ry = 0;                       // a ghost's place: s.x + rx, s.y + ry
    bool ghost = false;                          // the game no longer draws it: it has left the real screen, not the shown one
    std::vector<uint16_t> own;                   // its pixels, kept while it is near the screen's edge
};
static Axis g_cloud_x, g_cloud_y;                // RBG0's motion of its own
static float g_soften;
static Layer g_layer[4];
static std::vector<GLine> g_prev_lines;
static std::vector<GSetup> g_prev_setups;
static std::vector<Thing> g_things;
static SpriteFrame g_held;                      // the sprites of the field before
static uint64_t g_changes, g_change_field;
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
    return std::fabs(mx) <= g_cut && std::fabs(my) <= g_cut;
}

static bool same_rot(const std::vector<GLineR>& a, const std::vector<GLineR>& b) {
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].xsp != b[i].xsp || a[i].ysp != b[i].ysp || a[i].xp != b[i].xp || a[i].yp != b[i].yp) return false;
    return true;
}

// RBG0, when all its lines moved by the same (the map's clouds: twice the ground's step and a slow drift)
static bool rotation_scrolls(FieldPacket& p, int P) {
    const std::vector<GLine> &a = g_prev_lines, &b = p.check.lines;
    if (a.size() != b.size() || !p.check.setups[0].rbg_on || !g_prev_setups[0].rbg_on) return false;
    const int dx = b[0].r[0].xp - a[0].r[0].xp, dy = b[0].r[0].yp - a[0].r[0].yp;
    for (size_t y = 0; y < b.size(); ++y) {
        const GLineR &q = a[y].r[0], &r = b[y].r[0];
        if (r.xp - q.xp != dx || r.yp - q.yp != dy || r.xsp != q.xsp || r.ysp != q.ysp || r.ldx != q.ldx || r.ldy != q.ldy) return false;
    }
    double mx = dx / 1024.0, my = dy / 1024.0;
    if (std::fabs(mx) > 64 || std::fabs(my) > 64) { g_cloud_x = g_cloud_y = Axis{}; return false; }
    const Layer& g = g_layer[0];
    const double k = g.valid && std::fabs(mx - 2 * g.mx) < 0.5 && std::fabs(my - 2 * g.my) < 0.5 ? 2 : 0;
    g_cloud_x.field(mx - k * g.mx, P);
    g_cloud_y.field(my - k * g.my, P);
    p.rot[0] = (float)(g_cloud_x.from + k * (g.x.from + g.cam.from[0])); p.rot[1] = (float)(g_cloud_y.from + k * (g.y.from + g.cam.from[1]));
    p.rot[2] = (float)(g_cloud_x.lag + k * (g.x.lag + g.cam.lag[0]));   p.rot[3] = (float)(g_cloud_y.lag + k * (g.y.lag + g.cam.lag[1]));
    for (float v : p.rot) p.moves |= v != 0;
    return true;
}

// The map in perspective: where on the screen the ground now at (x, y) is when the ground is shown (ox, oy) further on;
// and how much larger things are there.
static void over_ground(const GField& f, double ox, double oy, double& x, double& y, double& size) {
    const int n = (int)f.lines.size();
    auto at = [&](double v, int what) {
        v = std::clamp(v, 0.0, n - 1.001);
        const int i = (int)v;
        const GLineN &a = f.lines[(size_t)i].n[0], &b = f.lines[(size_t)i + 1].n[0];
        const int p = what == 0 ? a.bx : what == 1 ? a.by : a.dx, q = what == 0 ? b.bx : what == 1 ? b.by : b.dx;
        return (p + (std::abs(q - p) < 64 * 256 ? (q - p) * (v - i) : 0)) / 256.0;
    };
    const double k = (double)n / f.h, y0 = std::clamp(y, 0.0, (double)f.h - 1);      // f's lines are finer than the game's
    const double sx = at(y0 * k, 0) + x * at(y0 * k, 2), sy = at(y0 * k, 1);
    double lo = std::max(0.0, y0 - 40), hi = std::min((double)f.h - 1, y0 + 40);
    for (int i = 0; i < 14; ++i) {
        const double mid = (lo + hi) / 2, d = at(mid * k, 1) - (sy - oy);
        if (std::fabs(d) < 512 ? d < 0 : d > 0) lo = mid; else hi = mid;
    }
    const double y1 = (lo + hi) / 2, d1 = at(y1 * k, 2);
    double src = sx - ox - at(y1 * k, 0);
    if (std::fabs(at(y1 * k, 0) - at(y0 * k, 0)) > 512 || d1 <= 0) { size = 1; return; }
    size = at(y0 * k, 2) / d1;
    x = src / d1;
    y += y1 - y0;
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
    g_cloud_x = g_cloud_y = Axis{};
}

void glide_forget() { forget(); }
void glide_skip(const SpriteFrame& sprites) { g_held = sprites; }

static void match(const SpriteFrame& f, bool ground, double camx, double camy, int P, int sw, int sh) {
    auto part = [](double v) { return std::fabs(v - std::round(v)) > 0.01; };
    const bool px = ground && part(camx), py = ground && part(camy);
    std::vector<Thing> now(f.s.size());
    std::vector<bool> used(g_things.size(), false);
    // nearest first: every pair that could be the same thing, by distance
    struct Pair { double d; size_t i, k; };
    std::vector<Pair> pairs;
    auto foot = [](const Sprite1& s, double& x, double& y) { x = s.x + s.w / 2.0; y = s.y + s.h; };
    const Soft& cam = g_layer[0].cam;
    for (size_t i = 0; i < f.s.size(); ++i)
        for (size_t k = 0; k < g_things.size(); ++k) {
            const Sprite1 &a = g_things[k].s, &b = f.s[i];
            if (a.colr != b.colr || a.pmod != b.pmod || std::abs(a.w - b.w) > 16 || std::abs(a.h - b.h) > 16) continue;
            double ax, ay, bx, by;
            foot(a, ax, ay); foot(b, bx, by);
            ax += g_things[k].rx; ay += g_things[k].ry;
            double d = std::max(std::fabs(bx - ax + camx), std::fabs(by - ay + camy));
            if (d <= g_cut) pairs.push_back({d + (a.srca != b.srca ? 2.0 : 0.0) + std::fabs((double)i - (double)k) * 0.01, i, k});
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
            double mx = b.x - a.x - o.rx + camx, my = (b.y + b.h) - (a.y + a.h) - o.ry + camy;
            // another drawing with other margins (turning round): not a move; go on as before
            if (std::abs(a.w - b.w) >= 4 && std::fabs(mx - t.x.steps[0]) > 2.5) mx = t.x.since <= P ? t.x.steps[0] : 0;
            if (std::abs(a.h - b.h) >= 4 && std::fabs(my - t.y.steps[0]) > 2.5) my = t.y.since <= P ? t.y.steps[0] : 0;
            // on the map the one who follows hops to her place when the walk starts or ends: not at once
            const double most = !ground && P > 1 && b.w < 40 && b.h > b.w ? 0.5 : 1e9;
            auto go = [&](Axis& a, double m, bool parts) {
                if (a.shaken(m) || (ground && a.stands(m, parts))) return;
                a.field(m, P, a.after ? std::min(most, std::fabs(m) + 1.5) : most);
            };
            go(t.x, mx, px);
            go(t.y, my, py);
            ++g_matched;
        } else ++g_new;
        t.s = f.s[i];
        const Sprite1& q = t.s;
        if (ground && (q.x < 24 || q.y < 24 || q.x + q.w > sw - 24 || q.y + q.h > sh - 24))
            t.own.assign(f.px.begin() + q.off, f.px.begin() + q.off + (size_t)q.bw * q.bh);
    }
    // The camera shown trails the real one: what has just left the real screen is still on the shown one.
    std::vector<Thing> ghosts;
    for (size_t k = 0; ground && k < g_things.size(); ++k) {
        Thing& t = g_things[k];
        if (used[k] || t.own.empty()) continue;
        t.rx -= camx; t.ry -= camy;
        const double x = t.s.x + t.rx, y = t.s.y + t.ry;
        const bool gone = x + t.s.w <= 2 || y + t.s.h <= 2 || x >= sw - 2 || y >= sh - 2;
        const double vx = x - cam.lag[0], vy = y - cam.lag[1];
        if (!gone || vx + t.s.w <= 0 || vy + t.s.h <= 0 || vx >= sw || vy >= sh) continue;
        t.ghost = true;
        t.x.field(0, P); t.y.field(0, P);
        ghosts.push_back(std::move(t));
    }
    now.insert(now.begin(), std::make_move_iterator(ghosts.begin()), std::make_move_iterator(ghosts.end()));
    g_things = std::move(now);
}

// b's sprites, each half way back to where a had it
static void middle(const SpriteFrame& a, const SpriteFrame& b, SpriteFrame& out) {
    out = b;
    std::vector<bool> used(a.s.size(), false);
    for (Sprite1& s : out.s) {
        int best = (int)kStep + 1;
        size_t at = 0;
        for (size_t k = 0; k < a.s.size(); ++k) {
            const Sprite1& o = a.s[k];
            if (used[k] || o.colr != s.colr || o.pmod != s.pmod || std::abs(o.w - s.w) > 4 || std::abs(o.h - s.h) > 4) continue;
            const int d = std::max(std::abs(o.x - s.x), std::abs(o.y - s.y));
            if (d < best) { best = d; at = k; }
        }
        if (best > (int)kStep) continue;
        used[at] = true;
        const Sprite1& o = a.s[at];
        s.x = (s.x + o.x) >> 1;
        s.y = ((s.y + s.h + o.y + o.h) >> 1) - s.h;
    }
}

void glide_field(FieldPacket& p, const SpriteFrame& sprites, uint64_t changes) {
    ++g_fieldno;
    g_cut = kStep * sat_speed();
    if (changes != g_changes) {
        g_gap = (int)std::clamp<uint64_t>(g_fieldno - g_change_field, 1, 4);
        g_changes = changes;
        g_change_field = g_fieldno;
    }
    p.moves = false;
    p.rot_from.clear();
    for (auto& n : p.nbg) std::fill(n, n + 4, 0.0f);
    std::fill(p.rot, p.rot + 4, 0.0f);
    auto soften = [&](double speed) {            // still: all of it; the ground moving a pixel a field: none
        const float full = (float)g_still_soften / 100.0f, want = full * (float)(1 - std::min(1.0, speed));
        p.soften0 = g_soften;
        g_soften += std::clamp(want - g_soften, -0.06f, 0.06f);
        p.soften1 = g_soften;
    };
    p.spr.clear();
    p.spr_ok = !sprites.why && sprites_give(p, sprites);
    if (!p.check.on || !g_glide_on) { soften(0); forget(); return; }
    ++g_fields;
    if (!p.spr_ok) { refused(sprites.why ? sprites.why : "the sprites do not add up"); soften(0); forget(); return; }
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
        l.cam.field(l.x.lag - l.x.from, l.y.lag - l.y.from, std::min(l.x.since, l.y.since) < P);
        p.nbg[n][0] = (float)(l.x.from + l.cam.from[0]); p.nbg[n][1] = (float)(l.y.from + l.cam.from[1]);
        p.nbg[n][2] = (float)(l.x.lag + l.cam.lag[0]); p.nbg[n][3] = (float)(l.y.lag + l.cam.lag[1]);
        for (float v : p.nbg[n]) p.moves |= v != 0;
    }
    const GChr& g = p.check.setups[0].chr[0];
    bool ground = g.on && !g.lined && !g.bitmap;
    const Layer& cam = g_layer[0];
    // Which of the game's steps VDP1's picture shows: where its list came just before the frame change, the one after
    // the ground's (Chestoria), else the ground's own (a dungeon with more to do); in some rooms it changes from field
    // to field. A door (a sprite) would leave its wall by a step each time. Shown is the list of the ground's step: this
    // field's, or the one of the field before; where that step was never drawn, the middle between the two.
    static bool towns;
    const bool by_step = ground && g_gap == 1;
    if (by_step != towns) { towns = by_step; if (sprites.early) g_things.clear(); }
    const bool before = by_step && sprites.early && !g_held.s.empty();
    static SpriteFrame between;
    if (before && !g_held.early) middle(g_held, sprites, between);
    const SpriteFrame& seen = !before ? sprites : g_held.early ? g_held : between;
    match(seen, ground, ground ? cam.mx : 0, ground ? cam.my : 0, P, p.check.w, p.check.h);
    const bool tilted = g.on && g.lined && cam.valid;
    {   // how fast the ground goes by on the screen; on the map, where Pike stands
        double v = std::max(std::fabs(p.nbg[0][2] - p.nbg[0][0]), std::fabs(p.nbg[0][3] - p.nbg[0][1]));
        if (tilted) v *= 256.0 / std::max(64, p.check.lines[p.check.lines.size() / 2].n[0].dx);
        soften(cam.valid ? v : 0);
    }
    p.spr_px = seen.px;
    for (const Thing& t : g_things) {
        GSprite s{};
        double cx0 = ground ? p.nbg[0][0] : 0, cy0 = ground ? p.nbg[0][1] : 0, cx1 = ground ? p.nbg[0][2] : 0, cy1 = ground ? p.nbg[0][3] : 0;
        s.a[0] = (float)(t.s.x + t.rx + t.x.from - cx0); s.a[1] = (float)(t.s.y + t.ry + t.y.from - cy0);
        s.b[0] = (float)(t.s.x + t.rx + t.x.lag - cx1);  s.b[1] = (float)(t.s.y + t.ry + t.y.lag - cy1);
        s.a[2] = s.b[2] = (float)t.s.w; s.a[3] = s.b[3] = (float)t.s.h;
        for (int e = 0; tilted && e < 2; ++e) {              // with the soft camera over the tilted ground
            float* r = e ? s.b : s.a;
            const double ox = e ? cam.cam.lag[0] : cam.cam.from[0], oy = e ? cam.cam.lag[1] : cam.cam.from[1];
            if (ox == 0 && oy == 0) continue;
            double size, x = r[0] + r[2] / 2.0, y = r[1] + r[3];
            over_ground(p.show, ox, oy, x, y, size);
            const double w = r[2] * size, h = r[3] * size;
            r[0] = (float)(x - w / 2); r[1] = (float)(y - h); r[2] = (float)w; r[3] = (float)h;
        }
        s.bw = t.s.bw; s.bh = t.s.bh; s.off = (int)t.s.off; s.mesh = t.s.mesh;
        if (t.ghost) { s.off = (int)p.spr_px.size(); p.spr_px.insert(p.spr_px.end(), t.own.begin(), t.own.end()); }
        s.cx0 = t.s.cx0; s.cy0 = t.s.cy0; s.cx1 = t.s.cx1; s.cy1 = t.s.cy1;
        p.moves |= s.a[0] != t.s.x || s.a[1] != t.s.y || s.b[0] != t.s.x || s.b[1] != t.s.y;
        p.spr.push_back(s);
    }
    if (p.spr_px.empty()) p.spr_px.push_back(0);
    g_held = sprites;
    if (rotation_scrolls(p, P)) { g_rot_cur.clear(); g_rot_prev.clear(); }
    else rotation(p);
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
