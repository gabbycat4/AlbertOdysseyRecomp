// saturnkit runtime — what the graphics card needs to compose a field: the buffers exactly as the shader
// (vdp2_comp.h) declares them, filled by vdp2_gpu_build (vdp2.cpp) from the state vdp2_compose reads.
#pragma once
#include "video.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>

struct GChr {
    int on, opaque, bitmap, cell2x2, word1, cnsm, colors, supp, plane_w, plane_h;
    int page_bytes, bm_w, bm_h, bm_addr, bm_pal, caos, prio, ratio, cc, offs, offs_b, bm_spr, bm_scc, lined;
    int plane[16];
};
struct GRot { int kx, ky, dkax, coef, coef1w, coef_mode, over, over_pn; };
struct GSetup {
    GChr chr[6];
    GRot rot[2];
    int rbg_on, rmode, crkte, perdot, bank[4], rprio, rratio, rcc, roffs, roffs_b;
    int wctl[6], back_offs, back_offs_b, add, sfprmd, sfccmd, sfsel, sfcode;
    int oa[3], ob[3];
    int sp_type, sp_mixed, sp_ccmode, sp_ccnum, sp_ccen, sp_offs, sp_offs_b, sp_caos;
    int sp_prs, sp_prm, sp_ccs, sp_ccm, sp_dcm, sp_prio[8], sp_ratio[8];
};
struct GLineN { int bx, by, dx, pad; };
struct GLineR { int xsp, ysp, xp, yp, ldx, ldy; uint32_t ka, coef; };
struct GLine { int setup, y; uint32_t back; int w0a, w0b, w1a, w1b, pad; GLineN n[4]; GLineR r[2]; };

struct GField {
    int w = 0, h = 0;                           // the game's picture
    bool on = false;                            // the display bit
    std::vector<GSetup> setups;
    std::vector<GLine> lines;                   // h * scale
    uint32_t cram[2048 + 1024];                 // colours (bit 31: the MSB), then colour RAM as it is
};
// The picture scale times as large. fine: the lines in between get their own line scroll and rotation, part of
// the way to the next line's (the shader samples such layers at every output pixel).
void vdp2_gpu_build(GField& f, int scale, bool fine);

// ---- one field on its way to the window -----------------------------------------------------------
// The game's thread fills it (host_submit), the window's thread shows it: several pictures, each a part t of
// the way (0 < t <= 1) from where things were shown at the end of the field before to where they go now.
struct GSprite {
    float a[4], b[4];                           // left, top, width, height on the game's screen: at t = 0 and t = 1
    int bw, bh, off, mesh;                      // its pixels (VDP1's framebuffer words), off into FieldPacket::spr_px
    int cx0, cy0, cx1, cy1;                     // the clipping rectangle
};
struct FieldPacket {
    std::chrono::steady_clock::time_point due;  // when its first picture belongs on the screen
    uint64_t vblank = 0;
    Frame ref;                                  // vdp2_compose's picture
    bool gpu = false;                           // the rest is filled
    int scale = 1, bank = 0;                    // bank: the card's buffers it was sent to
    GField check, show;                         // at 1x as the game has it; at scale
    std::vector<uint8_t> vram;
    std::vector<uint16_t> fb;                   // VDP1's finished picture
    std::vector<uint16_t> spr_px;
    std::vector<GSprite> spr;
    bool spr_ok = false;                        // the sprites one by one give exactly fb
    bool moves = false;                         // something is at another place at t = 0
    float nbg[4][4] = {};                       // NBG0-NBG3: x, y to add to the scroll at t = 0, at t = 1
    std::vector<GLineR> rot_from;               // RBG0's lines at u = 0 (empty: it does not move)
    float rot_u0 = 1, rot_u1 = 1;
    float rot[4] = {};                          // ... or: x, y to add to RBG0's place at t = 0, at t = 1
    float soften0 = 0, soften1 = 0;             // how much of the soft picture, at t = 0, at t = 1
    std::vector<uint8_t> raw;                   // what tools/gpu/vdp2_bench reads, for a field that differs
};

// ---- glide.cpp: where everything was and is, from the field's state ----------------------------------
void field_fill(FieldPacket& p, const Frame& ref, int scale);   // the field vdp2_compose has just composed into ref
void glide_field(FieldPacket& p, const SpriteFrame& sprites, uint64_t frame_changes);
void glide_skip(const SpriteFrame& sprites);     // faster battles: a field that is not shown
void glide_report();
extern std::atomic<bool> g_soft_camera;          // the soft camera (F7; SATURNKIT_CAMERA=0)
extern std::atomic<int> g_still_soften;          // still softening in % (F8; SATURNKIT_SOFTEN=0..100)
extern std::atomic<int> g_battle_speed;          // 1-3 (machine.cpp; the comfort menu)
extern std::atomic<int> g_few_battles;           // 1 all random battles, 2 half, 3 a third, 9 none (encounters.cpp)
extern std::atomic<bool> g_calm_hits;            // a hit figure sways instead of being thrown to and fro
extern std::atomic<bool> g_glide_on;                          // the switch (F10; SATURNKIT_GLIDE=0)

// ---- gpu.cpp: the window's thread ----------------------------------------------------------------------
bool gpu_open(void* (*proc)(const char*));       // a context is current; false: no graphics card picture
bool gpu_receive(FieldPacket& p);                // sent and checked against p.ref; false: show p.ref
void gpu_draw(const FieldPacket& p, float t);    // the received field's picture, into gpu_texture()
unsigned gpu_texture();                          // from (0, 0), w * scale by h * scale
void gpu_report();
extern std::atomic<bool> g_calm_map;             // the map in perspective: the mean of what is under a pixel (F6)
extern std::atomic<bool> g_gpu_on;                            // the switch (F9; SATURNKIT_GPU=0)
