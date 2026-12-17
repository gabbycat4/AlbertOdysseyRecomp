// The Phase 3 experiment ("WAY 1" of the plan): can the graphics card compose the whole Saturn picture from
// the Saturn's own memory, and how long does it take?
//
//     vdp2_bench CAPTURE... [--png DIR]
//
// Every CAPTURE is what vdp2_compose read for one field (build/gpu/caps). For each one: vdp2_compose (the
// processor, the picture the game shows today) against the shader at 1x, pixel for pixel; then the shader's
// time at 1x, 4x and 6x the game's size, 4x also "fine" (the map computed at every screen pixel). Then the
// heaviest capture at a steady 240 pictures a second, with everything a real picture needs: the set-up on
// the processor, the memory sent to the card, the shader. No window: EGL without a surface.
#include "../../saturnkit/runtime/vdp2.cpp"
#include "../../saturnkit/runtime/vdp2_comp.h"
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

static GField g_f;

// ---- OpenGL without a window ------------------------------------------------------------------
#define GLF(X) X(PFNGLGETSTRINGPROC, glGetString) X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLUNIFORM1FPROC, glUniform1f) X(PFNGLCREATEBUFFERSPROC, glCreateBuffers) \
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
    glNamedBufferData(g_buf[1], sizeof g_f.cram, g_f.cram, GL_STREAM_DRAW);
    glNamedBufferData(g_buf[2], sizeof g_fb, g_fb, GL_STREAM_DRAW);
    glNamedBufferData(g_buf[3], (GLsizeiptr)(g_f.setups.size() * sizeof(GSetup)), g_f.setups.data(), GL_STREAM_DRAW);
    glNamedBufferData(g_buf[4], (GLsizeiptr)(g_f.lines.size() * sizeof(GLine)), g_f.lines.data(), GL_STREAM_DRAW);
}
static void dispatch(int scale, bool fine) {
    glUniform1i(0, g_f.w); glUniform1i(1, g_f.h); glUniform1i(2, scale); glUniform1i(3, fine);
    glDispatchCompute((GLuint)(g_f.w * scale + 7) / 8, (GLuint)(g_f.h * scale + 7) / 8, 1);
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
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--png" && i + 1 < argc) pics = argv[++i];
        else if (a == "--reps" && i + 1 < argc) reps = std::atoi(argv[++i]);
        else caps.push_back(a);
    }
    if (caps.empty()) return die("vdp2_bench CAPTURE... [--png DIR] [--reps N]");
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

    GLuint sh = glCreateShader(GL_COMPUTE_SHADER), prog = glCreateProgram();
    const char* sp = kVdp2Comp;
    Clk::time_point tc = Clk::now();
    glShaderSource(sh, 1, &sp, nullptr); glCompileShader(sh); glAttachShader(prog, sh); glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) { char log[8192] = {}; glGetShaderInfoLog(sh, sizeof log, nullptr, log); std::fprintf(stderr, "%s\n", log); glGetProgramInfoLog(prog, sizeof log, nullptr, log); std::fprintf(stderr, "%s\n", log); return 1; }
    glUseProgram(prog);
    glUniform1f(9, 1.0f);                       // RBG0 at its own place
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
            std::vector<uint32_t> px((size_t)(g_f.w * s * g_f.h * s));
            glGetTextureSubImage(tex, 0, 0, 0, 0, g_f.w * s, g_f.h * s, 1, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)(px.size() * 4), px.data());
            return px;
        };
        long wrong = 0;
        vdp2_gpu_build(g_f, 1, false); upload(); dispatch(1, false);
        std::vector<uint32_t> px = read_back(1);
        for (size_t k = 0; k < px.size(); ++k) {
            uint32_t p = px[k];
            wrong += ((p & 0xFF) << 16 | (p & 0xFF00) | (p >> 16 & 0xFF)) != ref.px[k];
        }
        wrong_fields += wrong != 0;
        double r[4];
        const int scales[4] = {1, 4, 4, 6};
        for (int k = 0; k < 4; ++k) {
            vdp2_gpu_build(g_f, scales[k], k == 2); upload();
            std::vector<double> v;
            gpu_ms(scales[k], k == 2);
            for (int j = 0; j < reps; ++j) v.push_back(gpu_ms(scales[k], k == 2));
            r[k] = median(v);
            if (!pics.empty() && (k == 1 || k == 2)) write_ppm(pics + "/" + name + (k == 2 ? "-fine" : "-plain") + ".ppm", read_back(4), g_f.w * 4, g_f.h * 4);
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
        vdp2_gpu_build(g_f, 4, true); upload();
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
