// saturnkit runtime — VDP2's picture on the graphics card (an OpenGL 4.5 compute shader, vdp2_comp.h).
//
// vdp2_compose (the processor) stays the reference: every field the card's picture at 1x is compared with
// it, pixel for pixel, before anything of it is shown. Different: the processor's picture is shown as before, the
// field is counted, and the first few are written to out/wrong-VBLANK.bin for tools/gpu/vdp2_bench.
// Equal: the card draws the field's pictures at the size the window needs, each with the scroll screens, the
// rotation and the sprites part of the way to their places (glide.cpp), computed at every output pixel.
// SATURNKIT_GPU=0 starts with the switch off. All of it on the window's thread.
#include "saturn.h"
#include "video.h"
#include "vdp2_gpu.h"
#include "vdp2_comp.h"
#include <GL/glcorearb.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <utility>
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
    X(PFNGLGETTEXTURESUBIMAGEPROC, glGetTextureSubImage) X(PFNGLGETSHADERIVPROC, glGetShaderiv) X(PFNGLGETSTRINGPROC, glGetString) X(PFNGLGETERRORPROC, glGetError) \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) X(PFNGLUNIFORM1FPROC, glUniform1f) X(PFNGLUNIFORM2FPROC, glUniform2f) X(PFNGLUNIFORM2IPROC, glUniform2i) X(PFNGLBINDTEXTUREUNITPROC, glBindTextureUnit) \
    X(PFNGLUNIFORM2IVPROC, glUniform2iv) X(PFNGLCREATEVERTEXARRAYSPROC, glCreateVertexArrays) X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
    X(PFNGLCREATEFRAMEBUFFERSPROC, glCreateFramebuffers) X(PFNGLNAMEDFRAMEBUFFERTEXTUREPROC, glNamedFramebufferTexture) \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLCLEARBUFFERUIVPROC, glClearBufferuiv) X(PFNGLVIEWPORTPROC, glViewport) \
    X(PFNGLDRAWARRAYSINSTANCEDPROC, glDrawArraysInstanced) X(PFNGLFLUSHPROC, glFlush)
#define GPU_GL_DEFINE(T, n) static T n;
GPU_GL_FUNCS(GPU_GL_DEFINE)
#undef GPU_GL_DEFINE

std::atomic<bool> g_gpu_on;
std::atomic<bool> g_calm_map{true};
static bool g_ready;
static GLuint g_prog, g_soft_prog, g_soft_tex, g_sprite_prog, g_vao, g_fbo;
static GLuint g_bank[2][8];                     // the buffers of two fields: the one shown, the next one arriving
static int g_now;                               // ... the one received last
static GLuint g_check_tex, g_show_tex, g_spr_tex;
static int g_show_w, g_show_h;
static bool g_softened;                         // the last picture is in g_soft_tex
static uint64_t g_exact, g_wrong, g_off_fields;
static std::vector<float> g_ms;                 // each field's time in gpu_receive
static std::vector<float> g_draw_ms;            // ... and a picture's in gpu_draw (the processor's part)
using Clock = std::chrono::steady_clock;
static float ms_since(Clock::time_point t) { return std::chrono::duration<float, std::milli>(Clock::now() - t).count(); }

static GLuint make_texture(int w, int h, GLenum format = GL_RGBA8) {
    GLuint t;
    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glTextureStorage2D(t, 1, format, w, h);
    glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, format == GL_RGBA8 ? GL_LINEAR : GL_NEAREST);
    return t;
}

static GLuint program(std::initializer_list<std::pair<GLenum, const char*>> parts) {
    GLuint prog = glCreateProgram();
    char log[2048] = {};
    for (auto& [kind, src] : parts) {
        GLuint sh = glCreateShader(kind);
        glShaderSource(sh, 1, &src, nullptr);
        glCompileShader(sh);
        GLint built = 0;
        glGetShaderiv(sh, GL_COMPILE_STATUS, &built);
        if (!built) { glGetShaderInfoLog(sh, sizeof log, nullptr, log); sat_note("graphics card: %s", log); }
        glAttachShader(prog, sh);
    }
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) { glGetProgramInfoLog(prog, sizeof log, nullptr, log); sat_note("graphics card: a shader does not build: %s", log); return 0; }
    return prog;
}

bool gpu_open(void* (*proc)(const char*)) {
#define GPU_GL_LOAD(T, n)                                                           \
    if (!(n = reinterpret_cast<T>(proc(#n)))) { sat_note("graphics card: no %s", #n); return false; }
    GPU_GL_FUNCS(GPU_GL_LOAD)
#undef GPU_GL_LOAD
    g_prog = program({{GL_COMPUTE_SHADER, kVdp2Comp}});
    g_sprite_prog = program({{GL_VERTEX_SHADER, kSpriteVert}, {GL_FRAGMENT_SHADER, kSpriteFrag}});
    g_soft_prog = program({{GL_COMPUTE_SHADER, kSoftComp}});
    if (!g_prog || !g_sprite_prog || !g_soft_prog) return false;
    glCreateBuffers(8, g_bank[0]);
    glCreateBuffers(8, g_bank[1]);
    glCreateVertexArrays(1, &g_vao);
    glCreateFramebuffers(1, &g_fbo);
    g_check_tex = make_texture(352, 256);
    const char* e = std::getenv("SATURNKIT_GPU");
    g_gpu_on = !(e && e[0] == '0');
    g_ready = true;
    sat_note("graphics card: %s; its picture is %s (F9 switches)", (const char*)glGetString(GL_RENDERER), g_gpu_on ? "ON" : "off");
    return true;
}

template <class T> static void send(int slot, const std::vector<T>& v) {
    glNamedBufferData(g_bank[g_now][slot], (GLsizeiptr)(v.size() * sizeof(T)), v.data(), GL_STREAM_DRAW);
}
static void bind(int bank) { for (GLuint i = 0; i < 8; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, g_bank[bank][i]); }

static void compose(GLuint tex, const GField& f, int scale, bool fine, bool sprites) {
    glUseProgram(g_prog);
    glBindImageTexture(0, tex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    if (sprites) glBindImageTexture(1, g_spr_tex, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R16UI);
    glUniform1i(0, f.w); glUniform1i(1, f.h); glUniform1i(2, scale); glUniform1i(3, fine); glUniform1i(11, g_calm_map); glUniform1i(4, sprites);
    glDispatchCompute((GLuint)(f.w * scale + 7) / 8, (GLuint)(f.h * scale + 7) / 8, 1);
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
}
static void no_motion() {
    static const GLint zero[8] = {};
    glUseProgram(g_prog);
    glUniform2iv(5, 4, zero);
    glUniform1f(9, 1.0f);
    glUniform2i(10, 0, 0);
}

// what vdp2_compose read for this field, as tools/gpu/vdp2_bench takes it (the raster writes are not kept: 0)
static void write_capture(const std::string& path, const FieldPacket& p) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fwrite(p.vram.data(), 1, p.vram.size(), f);
    std::fwrite(p.raw.data(), 1, p.raw.size(), f);
    std::fwrite(p.fb.data(), 2, p.fb.size(), f);
    uint32_t n = 0;
    std::fwrite(&n, 4, 1, f);
    std::fclose(f);
}

static bool check(const FieldPacket& p) {
    const Frame& ref = p.ref;
    static std::vector<uint32_t> px;
    px.resize(ref.px.size());
    glGetTextureSubImage(g_check_tex, 0, 0, 0, 0, ref.w, ref.h, 1, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, (GLsizei)(px.size() * 4), px.data());
    size_t bad = 0, first = 0;
    for (size_t i = 0; i < px.size(); ++i)
        if ((px[i] & 0xFFFFFF) != ref.px[i] && bad++ == 0) first = i;
    if (!bad) { ++g_exact; return true; }
    if (++g_wrong <= 5) {
        std::string path = g_cfg.out + "/wrong-" + std::to_string(p.vblank) + ".bin";
        sat_note("graphics card: field %llu differs in %zu pixels, first at %zu,%zu: the old picture is shown; written to %s",
                 (unsigned long long)p.vblank, bad, first % (size_t)ref.w, first / (size_t)ref.w, path.c_str());
        write_capture(path, p);
    }
    return false;
}

bool gpu_receive(FieldPacket& p) {
    if (!g_ready || !g_gpu_on) return false;
    if (!p.gpu) { ++g_off_fields; return false; }
    Clock::time_point t = Clock::now();
    g_now ^= 1;                                  // the field shown now still needs the other
    p.bank = g_now;
    send(0, p.vram);
    glNamedBufferData(g_bank[g_now][1], sizeof p.check.cram, p.check.cram, GL_STREAM_DRAW);
    send(2, p.fb);
    send(3, p.check.setups);
    send(4, p.check.lines);
    static const std::vector<GLineR> none(2);
    send(5, p.rot_from.empty() ? none : p.rot_from);
    bind(p.bank);
    no_motion();
    compose(g_check_tex, p.check, 1, false, false);
    bool ok = check(p);
    if (ok) {
        send(3, p.show.setups);
        send(4, p.show.lines);
        if (!p.spr.empty()) { send(6, p.spr); send(7, p.spr_px); }
    }
    g_ms.push_back(ms_since(t));
    return ok;
}

void gpu_draw(const FieldPacket& p, float t) {
    Clock::time_point t0 = Clock::now();
    int w = p.show.w * p.scale, h = p.show.h * p.scale;
    if (w > g_show_w || h > g_show_h) {
        if (g_show_tex) { glDeleteTextures(1, &g_show_tex); glDeleteTextures(1, &g_spr_tex); glDeleteTextures(1, &g_soft_tex); }
        g_show_w = std::max(w, 352 * p.scale);
        g_show_h = std::max(h, 256 * p.scale);
        g_show_tex = make_texture(g_show_w, g_show_h);
        g_soft_tex = make_texture(g_show_w, g_show_h);
        g_spr_tex = make_texture(g_show_w, g_show_h, GL_R16UI);
        glNamedFramebufferTexture(g_fbo, GL_COLOR_ATTACHMENT0, g_spr_tex, 0);
    }
    bind(p.bank);
    bool sprites = p.moves && p.spr_ok;
    if (sprites) {
        static const GLuint nothing[4] = {};
        glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
        glViewport(0, 0, w, h);
        glClearBufferuiv(GL_COLOR, 0, nothing);
        if (!p.spr.empty()) {
            glUseProgram(g_sprite_prog);
            glBindVertexArray(g_vao);
            glUniform2f(0, (float)p.show.w, (float)p.show.h);
            glUniform1f(1, t);
            glUniform1i(2, p.scale);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)p.spr.size());
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    }
    no_motion();
    if (p.moves) {
        GLint off[8];
        for (int n = 0; n < 4; ++n)
            for (int a = 0; a < 2; ++a) off[n * 2 + a] = (GLint)std::lround((p.nbg[n][a] + (p.nbg[n][a + 2] - p.nbg[n][a]) * t) * 256.0f);
        glUniform2iv(5, 4, off);
        if (!p.rot_from.empty()) glUniform1f(9, p.rot_u0 + (p.rot_u1 - p.rot_u0) * t);
        glUniform2i(10, (GLint)std::lround((p.rot[0] + (p.rot[2] - p.rot[0]) * t) * 1024.0f), (GLint)std::lround((p.rot[1] + (p.rot[3] - p.rot[1]) * t) * 1024.0f));
    }
    compose(g_show_tex, p.show, p.scale, true, sprites);
    const float soft = p.soften0 + (p.soften1 - p.soften0) * t;
    g_softened = soft > 0.004f;
    if (g_softened) {
        glUseProgram(g_soft_prog);
        glBindTextureUnit(0, g_show_tex);
        glBindImageTexture(0, g_soft_tex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
        glUniform2i(0, w, h);
        glUniform1f(1, soft);
        glDispatchCompute((GLuint)(w + 7) / 8, (GLuint)(h + 7) / 8, 1);
        glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT);
    }
    glFlush();
    g_draw_ms.push_back(ms_since(t0));
}

unsigned gpu_texture() { return g_softened ? g_soft_tex : g_show_tex; }

// asked for by the game's thread as the run ends: nothing of OpenGL here
void gpu_report() {
    if (!g_ready) return;
    auto row = [](std::vector<float> v, const char* what) {
        std::sort(v.begin(), v.end());
        auto at = [&](double q) { return v.empty() ? 0.0f : v[std::min(v.size() - 1, (size_t)(q * (double)v.size()))]; };
        std::fprintf(stderr, "; %s: usual %.1f ms, 1 in 100 %.1f, longest %.1f", what, at(0.5), at(0.99), at(1.0));
    };
    std::fprintf(stderr, "  graphics card: %llu fields exact, WRONG %llu, %llu with the display off", (unsigned long long)g_exact,
                 (unsigned long long)g_wrong, (unsigned long long)g_off_fields);
    row(g_ms, "a field sent and checked");
    row(g_draw_ms, "a picture asked for");
    std::fprintf(stderr, "\n");
}
