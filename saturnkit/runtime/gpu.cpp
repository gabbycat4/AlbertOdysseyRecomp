// saturnkit runtime — VDP2's picture on the graphics card (an OpenGL 4.5 compute shader, vdp2_comp.h).
//
// vdp2_compose (the processor) stays the reference: every field the card's picture at 1x is compared with
// it, pixel for pixel, before anything is shown. Equal: the card's picture is shown, drawn at the size the
// window needs, with the line-scrolled and rotated layers (a map in perspective) computed at every output
// pixel. Different: the processor's picture is shown as before, the field is counted, and the first few are
// written to out/wrong-VBLANK.bin (what both read), to be looked at with tools/gpu/vdp2_bench.
// SATURNKIT_GPU=0 starts with the switch off, SATURNKIT_FINE=0 leaves the map's pixels as coarse as the game's.
#include "saturn.h"
#include "video.h"
#include "vdp2_gpu.h"
#include "vdp2_comp.h"
#include <GL/glcorearb.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>

#define GPU_GL_FUNCS(X) X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLCREATEBUFFERSPROC, glCreateBuffers) \
    X(PFNGLNAMEDBUFFERDATAPROC, glNamedBufferData) X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) X(PFNGLCREATETEXTURESPROC, glCreateTextures) \
    X(PFNGLDELETETEXTURESPROC, glDeleteTextures) X(PFNGLTEXTURESTORAGE2DPROC, glTextureStorage2D) \
    X(PFNGLTEXTUREPARAMETERIPROC, glTextureParameteri) X(PFNGLBINDIMAGETEXTUREPROC, glBindImageTexture) \
    X(PFNGLDISPATCHCOMPUTEPROC, glDispatchCompute) X(PFNGLMEMORYBARRIERPROC, glMemoryBarrier) \
    X(PFNGLGETTEXTURESUBIMAGEPROC, glGetTextureSubImage) X(PFNGLGETSTRINGPROC, glGetString) X(PFNGLGETERRORPROC, glGetError)
#define GPU_GL_DEFINE(T, n) static T n;
GPU_GL_FUNCS(GPU_GL_DEFINE)
#undef GPU_GL_DEFINE

bool g_gpu_on;
static bool g_ready, g_fine = true;
static GLuint g_buf[5], g_check_tex, g_show_tex;
static int g_show_w, g_show_h;
static GField g_field;
static uint64_t g_exact, g_wrong, g_off_fields;
static std::vector<float> g_ms;                 // each field's time here, for the report
using Clock = std::chrono::steady_clock;

static GLuint make_texture(int w, int h) {
    GLuint t;
    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glTextureStorage2D(t, 1, GL_RGBA8, w, h);
    glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    return t;
}

bool gpu_open(void* (*proc)(const char*)) {
#define GPU_GL_LOAD(T, n)                                                           \
    if (!(n = reinterpret_cast<T>(proc(#n)))) { sat_note("graphics card: no %s", #n); return false; }
    GPU_GL_FUNCS(GPU_GL_LOAD)
#undef GPU_GL_LOAD
    GLuint sh = glCreateShader(GL_COMPUTE_SHADER), prog = glCreateProgram();
    const char* src = kVdp2Comp;
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    glAttachShader(prog, sh);
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        glGetShaderInfoLog(sh, sizeof log, nullptr, log);
        sat_note("graphics card: the shader does not build: %s", log);
        return false;
    }
    glUseProgram(prog);
    glCreateBuffers(5, g_buf);
    for (GLuint i = 0; i < 5; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, g_buf[i]);
    g_check_tex = make_texture(352, 256);
    const char* e = std::getenv("SATURNKIT_GPU");
    const char* fi = std::getenv("SATURNKIT_FINE");
    g_gpu_on = !(e && e[0] == '0');
    g_fine = !(fi && fi[0] == '0');
    g_ready = true;
    sat_note("graphics card: %s; its picture is %s (F9 switches), the map at %s", (const char*)glGetString(GL_RENDERER),
             g_gpu_on ? "ON" : "off", g_fine ? "every screen pixel" : "the game's pixels");
    return true;
}

static void send_lines() {
    glNamedBufferData(g_buf[3], (GLsizeiptr)(g_field.setups.size() * sizeof(GSetup)), g_field.setups.data(), GL_STREAM_DRAW);
    glNamedBufferData(g_buf[4], (GLsizeiptr)(g_field.lines.size() * sizeof(GLine)), g_field.lines.data(), GL_STREAM_DRAW);
}

static void dispatch(GLuint tex, int scale, bool fine) {
    glBindImageTexture(0, tex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glUniform1i(0, g_field.w); glUniform1i(1, g_field.h); glUniform1i(2, scale); glUniform1i(3, fine);
    glDispatchCompute((GLuint)(g_field.w * scale + 7) / 8, (GLuint)(g_field.h * scale + 7) / 8, 1);
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
}

// what vdp2_compose read for this field, as tools/gpu/vdp2_bench takes it
static void write_capture(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fwrite(g_vdp2_vram, 1, sizeof g_vdp2_vram, f);
    std::fwrite(g_vdp2_cram, 1, sizeof g_vdp2_cram, f);
    std::fwrite(g_vdp2_regs, 1, sizeof g_vdp2_regs, f);
    std::fwrite(video_field_regs(), 1, 0x200, f);
    std::fwrite(vdp1_display(), 2, 512 * 256, f);
    uint32_t n = (uint32_t)video_raster_writes().size();
    std::fwrite(&n, 4, 1, f);
    for (const RasterWrite& w : video_raster_writes()) {
        int32_t e[4] = {w.line, w.off, w.size, (int32_t)w.value};
        std::fwrite(e, 4, 4, f);
    }
    std::fclose(f);
}

static bool check(const Frame& ref) {
    static std::vector<uint32_t> px;
    px.resize(ref.px.size());
    glGetTextureSubImage(g_check_tex, 0, 0, 0, 0, ref.w, ref.h, 1, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, (GLsizei)(px.size() * 4), px.data());
    size_t bad = 0, first = 0;
    for (size_t i = 0; i < px.size(); ++i)
        if ((px[i] & 0xFFFFFF) != ref.px[i] && bad++ == 0) first = i;
    if (!bad) { ++g_exact; return true; }
    if (++g_wrong <= 5) {
        std::string path = g_cfg.out + "/wrong-" + std::to_string(sat_vblanks()) + ".bin";
        sat_note("graphics card: field %llu differs in %zu pixels, first at %zu,%zu: the old picture is shown; written to %s",
                 (unsigned long long)sat_vblanks(), bad, first % (size_t)ref.w, first / (size_t)ref.w, path.c_str());
        write_capture(path);
    }
    return false;
}

bool gpu_compose(const Frame& ref, int scale) {
    if (!g_ready || !g_gpu_on) return false;
    Clock::time_point t = Clock::now();
    vdp2_gpu_build(g_field, 1, false);
    if (!g_field.on || g_field.w != ref.w || g_field.h != ref.h) { ++g_off_fields; return false; }
    glNamedBufferData(g_buf[0], sizeof g_vdp2_vram, g_vdp2_vram, GL_STREAM_DRAW);
    glNamedBufferData(g_buf[1], sizeof g_field.cram, g_field.cram, GL_STREAM_DRAW);
    glNamedBufferData(g_buf[2], 512 * 256 * 2, vdp1_display(), GL_STREAM_DRAW);
    send_lines();
    dispatch(g_check_tex, 1, false);
    bool ok = check(ref);
    if (ok) {
        scale = std::clamp(scale, 1, 8);
        int w = ref.w * scale, h = ref.h * scale;
        if (w > g_show_w || h > g_show_h) {
            if (g_show_tex) glDeleteTextures(1, &g_show_tex);
            g_show_w = std::max(w, 352 * scale);
            g_show_h = std::max(h, 256 * scale);
            g_show_tex = make_texture(g_show_w, g_show_h);
        }
        vdp2_gpu_build(g_field, scale, g_fine);
        send_lines();
        dispatch(g_show_tex, scale, g_fine);
    }
    g_ms.push_back(std::chrono::duration<float, std::milli>(Clock::now() - t).count());
    return ok;
}

unsigned gpu_texture() { return g_show_tex; }

void gpu_report() {
    if (!g_ready) return;
    std::sort(g_ms.begin(), g_ms.end());
    auto at = [](double q) { return g_ms.empty() ? 0.0f : g_ms[std::min(g_ms.size() - 1, (size_t)(q * (double)g_ms.size()))]; };
    GLenum e = glGetError();
    std::fprintf(stderr, "  graphics card: %llu fields exact, WRONG %llu, %llu with the display off; time a field: usual %.1f ms, 1 in 100 %.1f ms, longest %.1f ms%s\n",
                 (unsigned long long)g_exact, (unsigned long long)g_wrong, (unsigned long long)g_off_fields, at(0.5), at(0.99), at(1.0),
                 e == GL_NO_ERROR ? "" : "; OpenGL reports an error");
}
