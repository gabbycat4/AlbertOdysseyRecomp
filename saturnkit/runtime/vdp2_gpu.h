// saturnkit runtime — what the graphics card needs to compose a field: the buffers exactly as the shader
// (vdp2_comp.h) declares them, filled by vdp2_gpu_build (vdp2.cpp) from the state vdp2_compose reads.
#pragma once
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

// ---- gpu.cpp ------------------------------------------------------------------------------------
struct Frame;
bool gpu_open(void* (*proc)(const char*));       // a context is current; false: no graphics card picture
// The field vdp2_compose has just composed (ref), on the card: checked at 1x against ref, then drawn scale times
// as large. False: show ref (off, or the two differ).
bool gpu_compose(const Frame& ref, int scale);
unsigned gpu_texture();                          // the picture, from (0, 0), w * scale by h * scale
void gpu_report();
extern bool g_gpu_on;                            // the switch (F9; SATURNKIT_GPU=0)
