#pragma once
static const char kVdp2Comp[] = R"GLSL(#version 450 core
// VDP2's picture of a field on the graphics card: saturnkit/runtime/vdp2.cpp's per-pixel half, rule for
// rule (its set-up half stays on the processor and fills the buffers: vdp2_gpu_build, vdp2.cpp).
layout(local_size_x = 8, local_size_y = 8) in;
layout(rgba8, binding = 0) writeonly uniform image2D g_out;
layout(location = 0) uniform int W;             // the game's picture
layout(location = 1) uniform int H;
layout(location = 2) uniform int S;             // output pixels for a game pixel, each way
layout(location = 3) uniform int FINE;          // 1: the layers are sampled at every output pixel
layout(location = 4) uniform int SPR;           // 1: the sprite layer is g_spr (output pixels), 0: VDP1's picture
layout(location = 5) uniform ivec2 OFFS[4];     // added to NBG0-NBG3's scroll, 8 fraction bits
layout(location = 9) uniform float RU;          // RBG0: the part of the way from rfrom to its lines' own values
layout(location = 10) uniform ivec2 ROFF;       // added to RBG0's place, 10 fraction bits
layout(location = 11) uniform int AREA;         // 1: a layer drawn line by line (the map in perspective): the mean under a pixel
layout(r16ui, binding = 1) readonly uniform uimage2D g_spr;

struct Chr {
    int on, opaque, bitmap, cell2x2, word1, cnsm, colors, supp, plane_w, plane_h;
    int page_bytes, bm_w, bm_h, bm_addr, bm_pal, caos, prio, ratio, cc, offs, offs_b, bm_spr, bm_scc, lined;
    int plane[16];
};
struct Rot { int kx, ky, dkax, coef, coef1w, coef_mode, over, over_pn; };
struct Setup {
    Chr chr[6];                                 // NBG0-NBG3, RBG0 with parameter A, with B
    Rot rot[2];
    int rbg_on, rmode, crkte, perdot, bank[4], rprio, rratio, rcc, roffs, roffs_b;
    int wctl[6], back_offs, back_offs_b, add, sfprmd, sfccmd, sfsel, sfcode;
    int oa[3], ob[3];
    int sp_type, sp_mixed, sp_ccmode, sp_ccnum, sp_ccen, sp_offs, sp_offs_b, sp_caos;
    int sp_prs, sp_prm, sp_ccs, sp_ccm, sp_dcm, sp_prio[8], sp_ratio[8];
};
struct LineN { int bx, by, dx, pad; };
struct LineR { int xsp, ysp, xp, yp, ldx, ldy; uint ka, coef; };
struct Line { int setup, y; uint back; int w0a, w0b, w1a, w1b, pad; LineN n[4]; LineR r[2]; };

layout(std430, binding = 0) readonly buffer B0 { uint vram[]; };
layout(std430, binding = 1) readonly buffer B1 { uint cram[2048]; uint cram_raw[1024]; };
layout(std430, binding = 2) readonly buffer B2 { uint fb[]; };
layout(std430, binding = 3) readonly buffer B3 { Setup su[]; };
layout(std430, binding = 4) readonly buffer B4 { Line lines[]; };
layout(std430, binding = 5) readonly buffer B5 { LineR rfrom[]; };

struct Pix { uint rgb; int prio, ratio; bool cc, offs, offs_b, spr, scc, msb, direct; int dcc; };
const Pix NONE = Pix(0u, 0, 0, false, false, false, false, false, false, false, 0);
int si = 0;                                     // this line's set-up
int li = 0;                                     // this line

uint vb(uint a) { a &= 0x7FFFFu; return vram[a >> 2] >> ((a & 3u) * 8u) & 0xFFu; }
uint vw(uint a) { a &= 0x7FFFEu; uint v = vram[a >> 2] >> ((a & 2u) * 8u); return (v & 0xFFu) << 8 | (v >> 8 & 0xFFu); }
uint rgb555(uint v) { return (v & 0x1Fu) << 19 | (v >> 5 & 0x1Fu) << 11 | (v >> 10 & 0x1Fu) << 3; }
int sext(uint v, int bits) { return int(v << (32 - bits)) >> (32 - bits); }
bool bit(int v, int n) { return (v >> n & 1) != 0; }

bool dot_at(int c, uint base, int x, int y, int width, uint pal, inout Pix p) {
    uint i = uint(y * width + x), v;
    int colors = su[si].chr[c].colors;
    bool opaque = su[si].chr[c].opaque != 0;
    if (colors == 0) { v = vb(base + i / 2u); v = (i & 1u) != 0u ? v & 0xFu : v >> 4; }
    else if (colors == 1) v = vb(base + i);
    else if (colors == 2) v = vw(base + i * 2u) & 0x7FFu;
    else if (colors == 3) {
        uint w = vw(base + i * 2u);
        if ((w & 0x8000u) == 0u && !opaque) return false;
        p.rgb = rgb555(w); p.direct = true; p.msb = (w >> 15) != 0u;
        return true;
    } else {
        uint w = vw(base + i * 4u) << 16 | vw(base + i * 4u + 2u);
        if ((w >> 31) == 0u && !opaque) return false;
        p.rgb = (w & 0xFFu) << 16 | (w & 0xFF00u) | (w >> 16 & 0xFFu); p.direct = true; p.msb = (w >> 31) != 0u;
        return true;
    }
    if (v == 0u && !opaque) return false;
    uint index = colors == 0 ? pal * 16u + v : colors == 1 ? (pal & 0x70u) * 16u + v : v;
    uint e = cram[(index + uint(su[si].chr[c].caos)) & 0x7FFu];
    p.rgb = e & 0xFFFFFFu; p.msb = (e >> 31) != 0u; p.direct = false; p.dcc = int(v);
    return true;
}

bool cell_pixel(int c, int side, uint sx, uint sy, inout Pix p, int over_pn) {
#define C su[si].chr[c]
    uint pw = uint(C.plane_w) * 512u, ph = uint(C.plane_h) * 512u;
    uint cs = C.cell2x2 != 0 ? 16u : 8u;
    uint ix = sx % pw, iy = sy % ph, pnd = 0u;
    bool word1 = C.word1 != 0;
    if (over_pn < 0) {
        int pl = int(sy / ph) * side + int(sx / pw);
        uint page = (iy / 512u) * uint(C.plane_w) + ix / 512u;
        uint cx = (ix % 512u) / cs, cy = (iy % 512u) / cs;
        pnd = uint(C.plane[pl]) + page * uint(C.page_bytes) + (cy * (512u / cs) + cx) * (word1 ? 2u : 4u);
    }
    uint chr, pal;
    bool hf, vf;
    if (word1 || over_pn >= 0) {
        uint w = over_pn >= 0 ? uint(over_pn) : vw(pnd), supp = uint(C.supp);
        p.spr = (supp >> 9 & 1u) != 0u; p.scc = (supp >> 8 & 1u) != 0u;
        pal = C.colors == 0 ? (w >> 12 & 0xFu) | (supp >> 1 & 0x70u) : w >> 8 & 0x70u;
        if (C.cnsm == 0) {
            hf = (w & 0x400u) != 0u; vf = (w & 0x800u) != 0u;
            chr = cs == 16u ? (w & 0x3FFu) << 2 | (supp & 3u) | (supp & 0x1Cu) << 10 : (w & 0x3FFu) | (supp & 0x1Fu) << 10;
        } else {
            hf = vf = false;
            chr = cs == 16u ? (w & 0xFFFu) << 2 | (supp & 3u) | (supp & 0x10u) << 10 : (w & 0xFFFu) | (supp & 0x1Cu) << 10;
        }
    } else {
        uint w0 = vw(pnd), w1 = vw(pnd + 2u);
        hf = (w0 & 0x4000u) != 0u; vf = (w0 & 0x8000u) != 0u;
        p.spr = (w0 >> 13 & 1u) != 0u; p.scc = (w0 >> 12 & 1u) != 0u;
        pal = w0 & 0x7Fu;
        chr = w1 & 0x7FFFu;
    }
    uint px = ix % cs, py = iy % cs;
    if (hf) px = cs - 1u - px;
    if (vf) py = cs - 1u - py;
    const uint cell_bytes[5] = uint[5](32u, 64u, 128u, 128u, 256u);
    uint base = chr * 0x20u;
    if (cs == 16u) base += ((py >> 3) * 2u + (px >> 3)) * cell_bytes[min(C.colors, 4)];
    return dot_at(c, base, int(px & 7u), int(py & 7u), 8, pal, p);
}

bool nbg_at(int n, uint sx, uint sy, inout Pix p) {
    int c = n;
    if (C.bitmap != 0) {
        p.spr = C.bm_spr != 0; p.scc = C.bm_scc != 0;
        return dot_at(c, uint(C.bm_addr), int(sx & uint(C.bm_w - 1)), int(sy & uint(C.bm_h - 1)), C.bm_w, uint(C.bm_pal), p);
    }
    uint pw = uint(C.plane_w) * 512u, ph = uint(C.plane_h) * 512u;
    return cell_pixel(c, 2, sx & (pw * 2u - 1u), sy & (ph * 2u - 1u), p, -1);
}

bool nbg_pixel(int n, int X, inout Pix p) {
    int dx = lines[li].n[n].dx;
    int fx = FINE != 0 ? X * dx / S : (X / S) * dx;
    int x0 = lines[li].n[n].bx + fx + OFFS[n].x, y0 = lines[li].n[n].by + OFFS[n].y;
    if (AREA == 0 || FINE == 0 || su[si].chr[n].lined == 0) return nbg_at(n, uint(x0) >> 8, uint(y0) >> 8, p);
    // The ground in perspective: the mean of the map's pixels under this one, each by how much of it is covered.
    // One of them alone makes far rows 1 or 2 pixels high by turns, others with every step: they sparkle.
    int w = (X + 1) * dx / S - fx, to = li + 1 < H * S ? li + 1 : li, h = lines[to].n[n].by - lines[to == li ? li - 1 : li].n[n].by;
    if (w < 1 || w > 1024 || h < 1 || h > 1024) return nbg_at(n, uint(x0) >> 8, uint(y0) >> 8, p);
    w = min(w, 768); h = min(h, 768);
    vec3 sum = vec3(0.0);
    int drawn = 0, best = 0;
    for (int ya = y0; ya < y0 + h; ) {
        int yb = min(y0 + h, (ya & ~255) + 256);
        for (int xa = x0; xa < x0 + w; ) {
            int xb = min(x0 + w, (xa & ~255) + 256), part = (xb - xa) * (yb - ya);
            Pix q = NONE;
            if (nbg_at(n, uint(xa) >> 8, uint(ya) >> 8, q)) {
                sum += float(part) * vec3(q.rgb >> 16 & 0xFFu, q.rgb >> 8 & 0xFFu, q.rgb & 0xFFu);
                drawn += part;
                if (part > best) { best = part; p = q; }
            }
            xa = xb;
        }
        ya = yb;
    }
    if (drawn * 2 < w * h) return false;
    uvec3 m = uvec3(sum / float(drawn) + 0.5);
    p.rgb = m.x << 16 | m.y << 8 | m.z;
    return true;
}

uint coef_word(uint w) {
    if (su[si].crkte == 0) return vw(w * 2u);
    uint b = (0x800u + w * 2u) & 0xFFEu, v = cram_raw[b >> 2] >> ((b & 2u) * 8u);
    return (v & 0xFFu) << 8 | (v >> 8 & 0xFFu);
}
uint coef_at(int i, int x) {
    if (su[si].perdot == 0) return lines[li].r[i].coef;
    uint ka = lines[li].r[i].ka + uint(x * su[si].rot[i].dkax);
    bool w1 = su[si].rot[i].coef1w != 0;
    uint a = ((ka >> 10) << (w1 ? 0 : 1)) & (su[si].crkte != 0 ? 0x3FFu : 0x3FFFFu);
    if (su[si].bank[su[si].crkte != 0 ? 0 : int(a >> 16 & 3u)] == 0) return 0u;
    if (w1) { uint t = coef_word(a); return (uint(sext(t << 6, 21)) & 0xFFFFFFu) | (t & 0x8000u) << 16; }
    return coef_word(a) << 16 | coef_word(a + 1u);
}
int part(int a, int b) { return RU >= 1.0 ? b : a + int(round(float(b - a) * RU)); }
int mul16(int a, int b) { int hi, lo; imulExtended(a, b, hi, lo); return hi << 16 | int(uint(lo) >> 16); }

bool rbg_pixel(int X, inout Pix p) {
    int x = X / S, sel = su[si].rmode == 1 ? 1 : 0;
    uint k = 0u;
    if (su[si].rmode == 2) {
        k = su[si].rot[0].coef != 0 ? coef_at(0, x) : 0u;
        if ((k >> 31) != 0u) { sel = 1; k = lines[li].r[1].coef; }
    } else if (su[si].rot[sel].coef != 0) k = coef_at(sel, x);
#define R su[si].rot[sel]
#define L lines[li].r[sel]
    int lxsp = L.xsp, lysp = L.ysp, lxp = L.xp + ROFF.x, lyp = L.yp + ROFF.y;
    if (RU < 1.0) {
        int q = li * 2 + sel;
        lxsp = part(rfrom[q].xsp, lxsp); lysp = part(rfrom[q].ysp, lysp); lxp = part(rfrom[q].xp, lxp); lyp = part(rfrom[q].yp, lyp);
    }
    int c = 4 + sel, kx = R.kx, ky = R.ky;
    uint xp = uint(lxp);
    if (R.coef != 0) {
        if ((k >> 31) != 0u) return false;
        int v = sext(k, 24);
        if (R.coef_mode == 0) kx = ky = v;
        else if (R.coef_mode == 1) kx = v;
        else if (R.coef_mode == 2) ky = v;
        else xp = uint(v) << 2;
    }
    int ax = FINE != 0 ? L.ldx * X / S : L.ldx * x, ay = FINE != 0 ? L.ldy * X / S : L.ldy * x;
    uint ix = (xp + uint(mul16(kx, lxsp + ax))) >> 10, iy = (uint(lyp) + uint(mul16(ky, lysp + ay))) >> 10;
    uint mw = C.bitmap != 0 ? uint(C.bm_w) : uint(C.plane_w) * 2048u, mh = C.bitmap != 0 ? uint(C.bm_h) : uint(C.plane_h) * 2048u;
    bool outside = false;
    if (R.over == 3) outside = ((ix | iy) & ~511u) != 0u;
    else if (R.over != 0) outside = (ix & ~(mw - 1u)) != 0u || (iy & ~(mh - 1u)) != 0u;
    if (outside && (R.over & 2) != 0) return false;
    if (C.bitmap != 0) {
        p.spr = C.bm_spr != 0; p.scc = C.bm_scc != 0;
        return dot_at(c, uint(C.bm_addr), int(ix & (mw - 1u)), int(iy & (mh - 1u)), C.bm_w, uint(C.bm_pal), p);
    }
    return cell_pixel(c, 4, ix & (mw - 1u), iy & (mh - 1u), p, outside ? R.over_pn : -1);
#undef L
#undef R
}

bool sprite_pixel(uint d, inout Pix p) {
    if (d == 0u) return false;
    bool msb;
    if (su[si].sp_mixed != 0 && (d & 0x8000u) != 0u) {
        p.rgb = rgb555(d); p.prio = su[si].sp_prio[0]; p.ratio = su[si].sp_ratio[0]; msb = true;
    } else {
        if (su[si].sp_type >= 8) d &= 0xFFu;
        uint dc = d & uint(su[si].sp_dcm);
        if (dc == 0u) return false;
        p.prio = su[si].sp_prio[int(d) >> su[si].sp_prs & su[si].sp_prm];
        p.ratio = su[si].sp_ratio[int(d) >> su[si].sp_ccs & su[si].sp_ccm];
        uint e = cram[(dc + uint(su[si].sp_caos)) & 0x7FFu];
        p.rgb = e & 0xFFFFFFu; msb = (e >> 31) != 0u;
    }
    int m = su[si].sp_ccmode, n = su[si].sp_ccnum;
    p.cc = su[si].sp_ccen != 0 && (m == 0 ? p.prio <= n : m == 1 ? p.prio == n : m == 2 ? p.prio >= n : msb);
    p.offs = su[si].sp_offs != 0; p.offs_b = su[si].sp_offs_b != 0;
    return p.prio != 0;
}

bool windowed(int layer, int x) {
    int ctl = su[si].wctl[layer];
    if ((ctl & 0xA) == 0) return false;
    bool any_ = false, all_ = true;
    if ((ctl & 2) != 0) { bool a = (x >= lines[li].w0a && x <= lines[li].w0b) != bit(ctl, 0); any_ = any_ || a; all_ = all_ && a; }
    if ((ctl & 8) != 0) { bool a = (x >= lines[li].w1a && x <= lines[li].w1b) != bit(ctl, 2); any_ = any_ || a; all_ = all_ && a; }
    return (ctl & 0x80) != 0 ? all_ : any_;
}

// layer: 0-3 NBG0-NBG3, 4 RBG0
bool sf_code(int layer, Pix p) {
    int code = su[si].sfcode >> ((su[si].sfsel >> layer & 1) * 8) & 0xFF;
    return !p.direct && bit(code, (p.dcc & 0xE) >> 1);
}
int special_prio(int layer, int prio, Pix p) {
    int mode = su[si].sfprmd >> (layer * 2) & 3;
    if (mode == 0) return prio;
    bool b = mode == 1 ? p.spr : mode == 2 ? p.spr && sf_code(layer, p) : false;
    return (prio & ~1) | (b ? 1 : 0);
}
bool special_cc(int layer, bool cc, Pix p) {
    int mode = su[si].sfccmd >> (layer * 2) & 3;
    return mode == 0 ? cc : mode == 1 ? cc && p.scc : mode == 2 ? cc && p.scc && sf_code(layer, p) : cc && p.msb;
}

Pix top, second;
void consider(Pix p) {
    if (p.prio == 0) return;
    if (p.prio > top.prio) { second = top; top = p; }
    else if (p.prio > second.prio) second = p;
}

void main() {
    ivec2 o = ivec2(gl_GlobalInvocationID.xy);
    if (o.x >= W * S || o.y >= H * S) return;
    li = o.y;
    si = lines[li].setup;
    int x = o.x / S, y = lines[li].y;
    top = NONE; second = NONE;
    if (!windowed(0, x)) {
        uint a = uint(y * 512 + x);
        Pix p = NONE;
        uint d = SPR != 0 ? imageLoad(g_spr, o).r : fb[a >> 1] >> ((a & 1u) * 16u) & 0xFFFFu;
        if (sprite_pixel(d, p)) consider(p);
    }
    if (su[si].rbg_on != 0 && (su[si].rprio != 0 || (su[si].sfprmd >> 8 & 3) != 0) && !windowed(1, x)) {
        Pix p = NONE;
        if (rbg_pixel(o.x, p)) {
            p.prio = special_prio(4, su[si].rprio, p);
            p.ratio = su[si].rratio; p.cc = special_cc(4, su[si].rcc != 0, p);
            p.offs = su[si].roffs != 0; p.offs_b = su[si].roffs_b != 0;
            consider(p);
        }
    }
    for (int c = 0; c < 4; ++c) {
        if (C.on == 0 || (C.prio == 0 && (su[si].sfprmd >> (c * 2) & 3) == 0) || windowed(2 + c, x)) continue;
        Pix p = NONE;
        if (!nbg_pixel(c, o.x, p)) continue;
        p.prio = special_prio(c, C.prio, p);
        p.ratio = C.ratio; p.cc = special_cc(c, C.cc != 0, p); p.offs = C.offs != 0; p.offs_b = C.offs_b != 0;
        consider(p);
    }
    Pix back = NONE;
    back.rgb = lines[li].back; back.offs = su[si].back_offs != 0; back.offs_b = su[si].back_offs_b != 0;
    if (second.prio == 0) second = back;
    if (top.prio == 0) top = back;
    ivec3 t = ivec3(top.rgb >> 16 & 0xFFu, top.rgb >> 8 & 0xFFu, top.rgb & 0xFFu);
    if (top.cc) {
        ivec3 u = ivec3(second.rgb >> 16 & 0xFFu, second.rgb >> 8 & 0xFFu, second.rgb & 0xFFu);
        t = su[si].add != 0 ? min(t + u, ivec3(255)) : (t * (32 - top.ratio) + u * top.ratio) >> 5;
    }
    if (top.offs) {
        ivec3 f = top.offs_b ? ivec3(su[si].ob[0], su[si].ob[1], su[si].ob[2]) : ivec3(su[si].oa[0], su[si].oa[1], su[si].oa[2]);
        t = clamp(t + f, 0, 255);
    }
    imageStore(g_out, o, vec4(vec3(t) / 255.0, 1.0));
}
)GLSL";

// Still softening: a share AMOUNT of the picture's 1-2-1 mean. On a display that holds every picture, one that moves
// looks a little soft and the same one standing still razor sharp; this takes the jump out of it.
static const char kSoftComp[] = R"GLSL(#version 450 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D g_in;
layout(rgba8, binding = 0) writeonly uniform image2D g_out;
layout(location = 0) uniform ivec2 SIZE;
layout(location = 1) uniform float AMOUNT;
void main() {
    ivec2 o = ivec2(gl_GlobalInvocationID.xy);
    if (o.x >= SIZE.x || o.y >= SIZE.y) return;
    vec3 sum = vec3(0.0), mid = vec3(0.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec3 c = texelFetch(g_in, clamp(o + ivec2(x, y), ivec2(0), SIZE - 1), 0).rgb;
            sum += c * float((2 - abs(x)) * (2 - abs(y)));
            if (x == 0 && y == 0) mid = c;
        }
    imageStore(g_out, o, vec4(mix(mid, sum / 16.0, AMOUNT), 1.0));
}
)GLSL";

// The sprite layer for a picture between fields: every sprite's own pixels at its place there, in VDP1's order.
static const char kSpriteVert[] = R"GLSL(#version 450 core
struct Spr { float a[4]; float b[4]; int bw, bh, off, mesh; int cx0, cy0, cx1, cy1; };
layout(std430, binding = 6) readonly buffer B6 { Spr spr[]; };
layout(location = 0) uniform vec2 SIZE;         // the game's picture
layout(location = 1) uniform float T;
layout(location = 2) uniform int S;
flat out int id;
flat out vec4 rect;                             // in output pixels
void main() {
    id = gl_InstanceID;
    vec4 a = vec4(spr[id].a[0], spr[id].a[1], spr[id].a[2], spr[id].a[3]), b = vec4(spr[id].b[0], spr[id].b[1], spr[id].b[2], spr[id].b[3]);
    vec4 r = mix(a, b, T) * float(S);
    rect = vec4(floor(r.xy + 0.5), max(floor(r.zw + 0.5), vec2(1.0)));
    vec2 p = rect.xy + rect.zw * vec2(gl_VertexID & 1, gl_VertexID >> 1);
    gl_Position = vec4(p / (SIZE * float(S)) * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
static const char kSpriteFrag[] = R"GLSL(#version 450 core
struct Spr { float a[4]; float b[4]; int bw, bh, off, mesh; int cx0, cy0, cx1, cy1; };
layout(std430, binding = 6) readonly buffer B6 { Spr spr[]; };
layout(std430, binding = 7) readonly buffer B7 { uint px[]; };
layout(location = 2) uniform int S;
flat in int id;
flat in vec4 rect;
layout(location = 0) out uint word;
void main() {
    ivec2 g = ivec2(gl_FragCoord.xy) / S;
    if (g.x < spr[id].cx0 || g.y < spr[id].cy0 || g.x > spr[id].cx1 || g.y > spr[id].cy1) discard;
    if (spr[id].mesh != 0 && ((g.x ^ g.y) & 1) != 0) discard;
    ivec2 b = ivec2(spr[id].bw, spr[id].bh);
    ivec2 u = clamp(ivec2((gl_FragCoord.xy - rect.xy) * vec2(b) / rect.zw), ivec2(0), b - 1);
    uint i = uint(spr[id].off + u.y * b.x + u.x);
    word = px[i >> 1] >> ((i & 1u) * 16u) & 0xFFFFu;
    if (word == 0u) discard;
}
)GLSL";
