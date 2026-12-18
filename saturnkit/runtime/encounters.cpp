// Albert Odyssey — fewer random battles.
//
// Both overlays that walk (TWN: towns and dungeons, FLD: the world map) count while the party walks, and at every
// 16th count (FLD: every 16th field) throw dice: a battle comes if the count since the last one is more than
//     TWN   11 + random(danger * 6 / 5)          FLD   danger / 2 + random(danger)
// With "half" or "a third" the dice see the walk 2 or 3 times as slow: the count divided by it, and only every 2nd
// or 3rd throw made. So the battles come as the game means them to, after 2 or 3 times the way. The game's own count
// stays as it is; battles of the story do not come this way and are not touched.
// The places (tools/recomp.py, HOOKS): right after the count was taken into r8, which is used for nothing else.
#include "saturn.h"
#include "vdp2_gpu.h"

std::atomic<int> g_few_battles{1};              // as chosen (the comfort menu): 1 all, 2 half, 3 a third, 9 none
static int g_few = 1;                           // now

void encounters_vblank() { g_few = smpc_setting(SET_FEW, g_few_battles); }

static void dice(SH2Context& c, uint32_t throw_no) {
    if (g_few == 1) return;
    if (g_few == 9 || throw_no % (uint32_t)g_few) c.r[8] = 0;
    else c.r[8] /= (uint32_t)g_few;
}
void encounters_init() {
    sh2_hook_add(0x06094FC0u, [](SH2Context& c, uint32_t) { dice(c, c.r[8] / 16); });                 // TWN
    sh2_hook_add(0x06091F0Au, [](SH2Context& c, uint32_t) { dice(c, ld32(0x060EF0ECu) / 16); });      // FLD: its clock
}
