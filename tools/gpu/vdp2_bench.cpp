// The Phase 3 experiment ("WAY 1" of the plan): can the graphics card compose the whole Saturn picture from
// the Saturn's own memory, and how long does it take?
//
//     vdp2_bench SHADER CAPTURE... [--png DIR]
//
// Every CAPTURE is what vdp2_compose read for one field (build/gpu/caps). For each one: vdp2_compose (the
// processor, the picture the game shows today) against the shader at 1x, pixel for pixel; then the shader's
// time at 1x, 4x and 6x the game's size, 4x also "fine" (the map computed at every screen pixel). Then the
// heaviest capture at a steady 240 pictures a second, with everything a real picture needs: the set-up on
// the processor, the memory sent to the card, the shader. No window: EGL without a surface.
#include "../../saturnkit/runtime/vdp2.cpp"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>
#include <chrono>
#include <cstdarg>
#include <string>
#include <thread>
#include <vector>

// ---- what vdp2.cpp asks the rest of the runtime for -----------------------------------------
static uint8_t g_start[0x200];
static uint16_t g_fb[512 * 256];
static std::vector<RasterWrite> g_rw;
const std::vector<RasterWrite>& video_raster_writes() { return g_rw; }
const uint8_t* video_field_regs() { return g_start; }
const uint16_t* vdp1_display() { return g_fb; }
void sat_note(const char*, ...) {}

static bool load(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    bool ok = std::fread(g_vdp2_vram, 1, sizeof g_vdp2_vram, f) == sizeof g_vdp2_vram && std::fread(g_vdp2_cram, 1, sizeof g_vdp2_cram, f) == sizeof g_vdp2_cram &&
              std::fread(g_vdp2_regs, 1, 0x200, f) == 0x200 && std::fread(g_start, 1, 0x200, f) == 0x200 && std::fread(g_fb, 2, 512 * 256, f) == 512 * 256;
    uint32_t n = 0;
    ok = ok && std::fread(&n, 4, 1, f) == 1;
    g_rw.clear();
    for (uint32_t i = 0; ok && i < n; ++i) {
        int32_t e[4];
        ok = std::fread(e, 4, 4, f) == 4;
        g_rw.push_back({e[0], (uint16_t)e[1], (uint8_t)e[2], (uint32_t)e[3]});
    }
    std::fclose(f);
    return ok;
}

// ---- the buffers, as vdp2.comp declares them --------------------------------------------------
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

static GChr chr_of(const Nbg& s, const uint32_t* planes, int count) {
    GChr c{};
    c.on = s.on; c.opaque = s.opaque; c.bitmap = s.bitmap; c.cell2x2 = s.cell2x2; c.word1 = s.word1; c.cnsm = s.cnsm;
    c.colors = s.colors; c.supp = s.supp; c.plane_w = s.plane_w; c.plane_h = s.plane_h; c.page_bytes = (int)s.page_bytes;
    c.bm_w = s.bm_w; c.bm_h = s.bm_h; c.bm_addr = (int)s.bm_addr; c.bm_pal = s.bm_pal; c.caos = (int)s.caos;
    c.prio = s.prio; c.ratio = s.ratio; c.cc = s.cc; c.offs = s.offset; c.offs_b = s.offset_b;
    c.bm_spr = s.bm_spr; c.bm_scc = s.bm_scc; c.lined = s.line;
    for (int i = 0; i < count; ++i) c.plane[i] = (int)planes[i];
    return c;
}

static std::vector<GSetup> g_setups;
static std::vector<GLine> g_lines;
static uint32_t g_cram_up[2048 + 1024];
static int g_w, g_h;

static void one_setup(const Nbg* nbg, const Rbg& r) {
    GSetup g{};
    for (int n = 0; n < 4; ++n) g.chr[n] = chr_of(nbg[n], nbg[n].plane, 4);
    for (int i = 0; i < 2; ++i) {
        const RotParam& p = r.par[i];
        g.chr[4 + i] = chr_of(p.chr, p.plane, 16);
        g.rot[i] = {p.kx, p.ky, p.dkax, p.coef, p.coef1w, p.coef_mode, p.over, p.over_pn};
    }
    g.rbg_on = r.on; g.rmode = r.mode; g.crkte = r.crkte; g.perdot = r.perdot;
    for (int b = 0; b < 4; ++b) g.bank[b] = r.bank_coef[b];
    g.rprio = r.prio; g.rratio = r.ratio; g.rcc = r.cc; g.roffs = r.offset; g.roffs_b = r.offset_b;
    for (int i = 0; i < 6; ++i) g.wctl[i] = wctl_of(i) & 0x8F;
    g.back_offs = reg(0x110) >> 5 & 1; g.back_offs_b = reg(0x112) >> 5 & 1;
    g.add = reg(0xEC) >> 8 & 1;
    g.sfprmd = reg(0xEA); g.sfccmd = reg(0xEE); g.sfsel = reg(0x24); g.sfcode = reg(0x26);
    for (int i = 0; i < 3; ++i) {
        g.oa[i] = sext(reg(0x114 + i * 2) & 0x1FF, 9);
        g.ob[i] = sext(reg(0x11A + i * 2) & 0x1FF, 9);
    }
    uint16_t spctl = reg(0xE0);
    const SpriteType& t = kTypes[spctl & 0xF];
    g.sp_type = spctl & 0xF; g.sp_mixed = spctl >> 5 & 1; g.sp_ccmode = spctl >> 12 & 3; g.sp_ccnum = spctl >> 8 & 7;
    g.sp_ccen = reg(0xEC) >> 6 & 1; g.sp_offs = reg(0x110) >> 6 & 1; g.sp_offs_b = reg(0x112) >> 6 & 1;
    g.sp_caos = (reg(0xE6) >> 4 & 7) << 8;
    g.sp_prs = t.pr_shift; g.sp_prm = t.pr_mask; g.sp_ccs = t.cc_shift; g.sp_ccm = t.cc_mask; g.sp_dcm = t.dc_mask;
    for (int i = 0; i < 8; ++i) {
        g.sp_prio[i] = reg(0xF0 + (i / 2) * 2) >> ((i & 1) * 8) & 7;
        g.sp_ratio[i] = reg(0x100 + (i / 2) * 2) >> ((i & 1) * 8) & 0x1F;
    }
    g_setups.push_back(g);
}

// vdp2_compose's set-up half, for a picture scale times as large; fine: the lines in between get their own
// line scroll and rotation, part of the way to the next line's
static void build(int scale, bool fine) {
    g_w = (reg(0x00) & 7) == 1 ? 352 : 320;
    g_h = vdp2_lines();
    g_setups.clear();
    g_lines.assign((size_t)g_h * scale, GLine{});
    static Nbg nbg[4];
    static Rbg rbg;
    auto setup = [&] { for (int n = 0; n < 4; ++n) setup_nbg(n, nbg[n]); setup_rbg(rbg); setup_windows(); one_setup(nbg, rbg); };
    for (uint32_t i = 0; i < 2048; ++i) { bool m; uint32_t c = cram(i, &m); g_cram_up[i] = c | (m ? 0x80000000u : 0); }
    std::memcpy(g_cram_up + 2048, g_vdp2_cram, sizeof g_vdp2_cram);
    setup();
    uint8_t end_regs[0x200], cur[0x200];
    size_t next = 0;
    if (!g_rw.empty()) {
        std::memcpy(end_regs, g_vdp2_regs, sizeof end_regs);
        std::memcpy(cur, g_vdp2_regs, sizeof cur);
        for (const RasterWrite& w : g_rw)
            for (int b = 0; b < w.size; ++b) cur[(w.off + b) & 0x1FF] = g_start[(w.off + b) & 0x1FF];
    }
    for (int y = 0; y < g_h; ++y) {
        if (!g_rw.empty()) {
            bool changed = y == 0;
            for (; next < g_rw.size() && g_rw[next].line <= y; ++next, changed = true)
                for (int b = 0; b < g_rw[next].size; ++b)
                    cur[(g_rw[next].off + b) & 0x1FF] = (uint8_t)(g_rw[next].value >> (8 * (g_rw[next].size - 1 - b)));
            if (changed) { std::memcpy(g_vdp2_regs, cur, sizeof cur); setup(); }
        }
        uint32_t bk = ((uint32_t)(reg(0xAC) & 7) << 16 | reg(0xAE)) * 2;
        GLine l{};
        l.setup = (int)g_setups.size() - 1;
        l.y = y;
        l.back = rgb555(vw(bk + (reg(0xAC) & 0x8000 ? (uint32_t)y * 2 : 0)));
        int sh = (reg(0x00) & 6) ? 0 : 1, e[2][2];
        for (int i = 0; i < 2; ++i) {
            const Window& w = g_win[i];
            e[i][0] = w.x0; e[i][1] = w.x1;
            if (w.lines) { e[i][0] = (vw(w.table + (uint32_t)y * 4) & 0x3FF) >> sh; e[i][1] = (vw(w.table + (uint32_t)y * 4 + 2) & 0x3FF) >> sh; }
            if (y < w.y0 || y > w.y1) { e[i][0] = 1; e[i][1] = 0; }
        }
        l.w0a = e[0][0]; l.w0b = e[0][1]; l.w1a = e[1][0]; l.w1b = e[1][1];
        for (int k = 0; k < scale; ++k) {
            GLine m = l;
            for (int n = 0; n < 4; ++n) {
                const Nbg& s = nbg[n];
                if (!s.line) { m.n[n] = {s.sx, s.sy + y * s.dy, s.dx, 0}; continue; }
                auto mix = [&](const int32_t* t) {
                    int d = fine && y + 1 < g_h ? t[y + 1] - t[y] : 0;
                    return t[y] + (std::abs(d) < 64 * 256 ? d * k / scale : 0);
                };
                m.n[n] = {mix(s.lx), mix(s.ly), mix(s.ldx), 0};
            }
            for (int i = 0; rbg.on && i < 2; ++i) {
                RotParam& p = rbg.par[i];
                int64_t Y = fine ? (int64_t)y * scale + k : (int64_t)y * scale;
                int64_t x0 = p.xst + p.dxst * Y / scale - p.px * 1024, y0 = p.yst + p.dyst * Y / scale - p.py * 1024, z0 = p.zst - p.pz * 1024;
                if (k == 0 && i == 0) rbg_line(rbg, y);
                m.r[i] = {(int32_t)((p.m[0] * x0 + p.m[1] * y0 + p.m[2] * z0) >> 10), (int32_t)((p.m[3] * x0 + p.m[4] * y0 + p.m[5] * z0) >> 10),
                          p.xp, p.yp, p.ldx, p.ldy, p.ka, p.line_coef};
            }
            g_lines[(size_t)y * scale + k] = m;
        }
    }
    if (!g_rw.empty()) std::memcpy(g_vdp2_regs, end_regs, sizeof end_regs);
}

// ---- OpenGL without a window ------------------------------------------------------------------
#define GLF(X) X(PFNGLGETSTRINGPROC, glGetString) X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLCREATEBUFFERSPROC, glCreateBuffers) \
    X(PFNGLNAMEDBUFFERDATAPROC, glNamedBufferData) X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) X(PFNGLCREATETEXTURESPROC, glCreateTextures) \
    X(PFNGLTEXTURESTORAGE2DPROC, glTextureStorage2D) X(PFNGLBINDIMAGETEXTUREPROC, glBindImageTexture) X(PFNGLDISPATCHCOMPUTEPROC, glDispatchCompute) \
    X(PFNGLMEMORYBARRIERPROC, glMemoryBarrier) X(PFNGLGETTEXTURESUBIMAGEPROC, glGetTextureSubImage) X(PFNGLGENQUERIESPROC, glGenQueries) \
    X(PFNGLBEGINQUERYPROC, glBeginQuery) X(PFNGLENDQUERYPROC, glEndQuery) X(PFNGLGETQUERYOBJECTUI64VPROC, glGetQueryObjectui64v) \
    X(PFNGLFINISHPROC, glFinish) X(PFNGLGETERRORPROC, glGetError) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)
#define D(T, n) static T n;
GLF(D)
#undef D

static int die(const char* what) { std::fprintf(stderr, "vdp2_bench: %s\n", what); return 1; }
using Clk = std::chrono::steady_clock;
static double ms_since(Clk::time_point t) { return std::chrono::duration<double, std::milli>(Clk::now() - t).count(); }
static GLuint g_buf[5], g_q;

static void upload() {
    glNamedBufferData(g_buf[0], sizeof g_vdp2_vram, g_vdp2_vram, GL_STREAM_DRAW);
    glNamedBufferData(g_buf[1], sizeof g_cram_up, g_cram_up, GL_STREAM_DRAW);
    glNamedBufferData(g_buf[2], sizeof g_fb, g_fb, GL_STREAM_DRAW);
    glNamedBufferData(g_buf[3], (GLsizeiptr)(g_setups.size() * sizeof(GSetup)), g_setups.data(), GL_STREAM_DRAW);
    glNamedBufferData(g_buf[4], (GLsizeiptr)(g_lines.size() * sizeof(GLine)), g_lines.data(), GL_STREAM_DRAW);
}
static void dispatch(int scale, bool fine) {
    glUniform1i(0, g_w); glUniform1i(1, g_h); glUniform1i(2, scale); glUniform1i(3, fine);
    glDispatchCompute((GLuint)(g_w * scale + 7) / 8, (GLuint)(g_h * scale + 7) / 8, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
}
static double gpu_ms(int scale, bool fine) {
    glBeginQuery(GL_TIME_ELAPSED, g_q);
    dispatch(scale, fine);
    glEndQuery(GL_TIME_ELAPSED);
    GLuint64 ns = 0;
    glGetQueryObjectui64v(g_q, GL_QUERY_RESULT, &ns);
    return (double)ns / 1e6;
}
static double median(std::vector<double> v, double q = 0.5) { std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, (size_t)(q * (double)v.size()))]; }

static void write_ppm(const std::string& path, const std::vector<uint32_t>& px, int w, int h) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6 %d %d 255\n", w, h);
    for (uint32_t p : px) { uint8_t b[3] = {(uint8_t)p, (uint8_t)(p >> 8), (uint8_t)(p >> 16)}; std::fwrite(b, 1, 3, f); }
    std::fclose(f);
}

int main(int argc, char** argv) {
    std::vector<std::string> caps;
    std::string pics;
    int reps = 40;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--png" && i + 1 < argc) pics = argv[++i];
        else if (a == "--reps" && i + 1 < argc) reps = std::atoi(argv[++i]);
        else caps.push_back(a);
    }
    if (caps.empty()) return die("vdp2_bench SHADER CAPTURE... [--png DIR] [--reps N]");
    auto plat = (PFNEGLGETPLATFORMDISPLAYPROC)eglGetProcAddress("eglGetPlatformDisplay");
    EGLDisplay dpy = plat ? plat(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, nullptr, nullptr) : EGL_NO_DISPLAY;
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) return die("no EGL display without a window");
    eglBindAPI(EGL_OPENGL_API);
    const EGLint want[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, want);
    if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) return die("no OpenGL 4.5 context");
#define G(T, n) if (!(n = (T)eglGetProcAddress(#n))) return die("OpenGL: no " #n);
    GLF(G)
    std::printf("card: %s, %s\n", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));

    std::string src;
    if (FILE* f = std::fopen(argv[1], "rb")) { char b[4096]; size_t n; while ((n = std::fread(b, 1, sizeof b, f)) > 0) src.append(b, n); std::fclose(f); }
    GLuint sh = glCreateShader(GL_COMPUTE_SHADER), prog = glCreateProgram();
    const char* sp = src.c_str();
    Clk::time_point tc = Clk::now();
    glShaderSource(sh, 1, &sp, nullptr); glCompileShader(sh); glAttachShader(prog, sh); glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) { char log[8192] = {}; glGetShaderInfoLog(sh, sizeof log, nullptr, log); std::fprintf(stderr, "%s\n", log); glGetProgramInfoLog(prog, sizeof log, nullptr, log); std::fprintf(stderr, "%s\n", log); return 1; }
    glUseProgram(prog);
    std::printf("shader compiled in %.0f ms\n", ms_since(tc));
    glCreateBuffers(5, g_buf);
    for (GLuint i = 0; i < 5; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, g_buf[i]);
    GLuint tex;
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_RGBA8, 352 * 6, 256 * 6);
    glBindImageTexture(0, tex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glGenQueries(1, &g_q);

    std::printf("%-14s %9s %8s | card, ms: %7s %7s %7s %7s\n", "field", "wrong px", "cpu ms", "1x", "4x", "4x fine", "6x");
    int wrong_fields = 0;
    double worst = 0, worst4 = 0;
    size_t heavy = 0;
    for (size_t i = 0; i < caps.size(); ++i) {
        if (!load(caps[i].c_str())) return die(("cannot read " + caps[i]).c_str());
        std::string name = caps[i].substr(caps[i].rfind('/') + 1);
        name = name.substr(0, name.rfind('.'));
        Frame ref;
        Clk::time_point t = Clk::now();
        vdp2_compose(ref);
        double cpu = ms_since(t);
        if (!(reg(0) & 0x8000)) { std::printf("%-14s display off\n", name.c_str()); continue; }
        auto read_back = [&](int s) {
            std::vector<uint32_t> px((size_t)(g_w * s * g_h * s));
            glGetTextureSubImage(tex, 0, 0, 0, 0, g_w * s, g_h * s, 1, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)(px.size() * 4), px.data());
            return px;
        };
        long wrong = 0;
        build(1, false); upload(); dispatch(1, false);
        std::vector<uint32_t> px = read_back(1);
        for (size_t k = 0; k < px.size(); ++k) {
            uint32_t p = px[k];
            wrong += ((p & 0xFF) << 16 | (p & 0xFF00) | (p >> 16 & 0xFF)) != ref.px[k];
        }
        wrong_fields += wrong != 0;
        double r[4];
        const int scales[4] = {1, 4, 4, 6};
        for (int k = 0; k < 4; ++k) {
            build(scales[k], k == 2); upload();
            std::vector<double> v;
            gpu_ms(scales[k], k == 2);
            for (int j = 0; j < reps; ++j) v.push_back(gpu_ms(scales[k], k == 2));
            r[k] = median(v);
            if (!pics.empty() && (k == 1 || k == 2)) write_ppm(pics + "/" + name + (k == 2 ? "-fine" : "-plain") + ".ppm", read_back(4), g_w * 4, g_h * 4);
        }
        if (r[2] > worst4) { worst4 = r[2]; heavy = i; }
        worst = std::max(worst, r[3]);
        std::printf("%-14s %9ld %8.2f |           %7.3f %7.3f %7.3f %7.3f\n", name.c_str(), wrong, cpu, r[0], r[1], r[2], r[3]);
    }
    std::printf("\nself-check: %d of %zu fields differ from the processor's picture\n", wrong_fields, caps.size());
    std::printf("slowest field: %.3f ms at 4x fine, %.3f ms at 6x\n", worst4, worst);

    // a steady 240 a second for 8 s: the card may run at a low clock when it has little to do
    load(caps[heavy].c_str());
    std::vector<double> cpu, card, all;
    Clk::time_point due = Clk::now();
    int n = reps >= 40 ? 1920 : 20;
    for (int i = 0; i < n; ++i) {
        std::this_thread::sleep_until(due);
        due += std::chrono::nanoseconds(4170833);
        Clk::time_point t = Clk::now();
        build(4, true); upload();
        cpu.push_back(ms_since(t));
        card.push_back(gpu_ms(4, true));
        all.push_back(ms_since(t));
    }
    auto row = [&](const char* w, const std::vector<double>& v) { std::printf("  %-34s median %6.3f  1 in 100 %6.3f  worst %6.3f ms\n", w, median(v), median(v, 0.99), median(v, 1.0)); };
    std::printf("\n%s, %d pictures at 240 a second, 4x fine (budget 4.17 ms each):\n", caps[heavy].substr(caps[heavy].rfind('/') + 1).c_str(), n);
    row("processor: set-up and sending", cpu);
    row("card: the picture", card);
    row("all of it, start to finished", all);
    return 0;
}
