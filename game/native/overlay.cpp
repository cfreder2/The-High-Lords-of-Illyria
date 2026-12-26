#include "overlay.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <unordered_map>

#include "../render/gl.h"
#include "third_party/illyria_serif.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wconversion"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wsign-conversion"
#pragma clang diagnostic ignored "-Wold-style-cast"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "third_party/stb_truetype.h"
#pragma clang diagnostic pop

namespace illyria::native {

namespace {

#ifdef __EMSCRIPTEN__
#define ILLYRIA_GLSL "#version 300 es\nprecision highp float;\n"
#else
#define ILLYRIA_GLSL "#version 410 core\n"
#endif

const char* kVertex = ILLYRIA_GLSL R"(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColour;
layout(location = 2) in vec2 aUV;
uniform vec2 uSize;
out vec4 vColour;
out vec2 vUV;
void main() {
    vColour = aColour;
    vUV = aUV;
    gl_Position = vec4(aPos.x / uSize.x * 2.0 - 1.0, 1.0 - aPos.y / uSize.y * 2.0, 0.0, 1.0);
})";

const char* kFragment = ILLYRIA_GLSL R"(
in vec4 vColour;
in vec2 vUV;
uniform sampler2D uTexture;
uniform float uLetters;
out vec4 outColour;
void main() {
    vec4 t = texture(uTexture, vUV);
    outColour = vColour * mix(t, vec4(1.0, 1.0, 1.0, t.r), uLetters);
})";

constexpr int kSheet = 2048;       // the letters' sheet, a byte a texel
constexpr int kWhite = 4;          // its white patch, in the corner
constexpr float kEm = 1.36f;       // the em of a `size`: its capitals come out 0.9 of the size
constexpr float kBaseline = 0.93f; // the baseline under the top of the line, of the size
constexpr float kSmall = 0.79f;    // a small capital, of a capital

GLuint compile(GLenum type, const char* source) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &source, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "overlay shader: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

// The next letter of UTF-8 text (a stray byte is itself), and `at` moved past it.
int nextLetter(const std::string& s, size_t& at) {
    const auto byte = [&](size_t i) { return i < s.size() ? static_cast<unsigned char>(s[i]) : 0; };
    const int b = byte(at);
    const int more = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
    int code = more == 3 ? b & 7 : more == 2 ? b & 15 : more == 1 ? b & 31 : b;
    for (int k = 1; k <= more; ++k) code = code << 6 | (byte(at + static_cast<size_t>(k)) & 63);
    at += static_cast<size_t>(more) + 1;
    return code;
}

int capital(int code) { return (code >= 'a' && code <= 'z') || (code >= 0xE0 && code <= 0xFE && code != 0xF7) ? code - 32 : code; }

}  // namespace

struct Overlay::Font {
    struct Glyph {
        float u0, v0, u1, v1;    // on the sheet
        float dx, dy, w, h;      // pixels from the pen on the baseline
    };
    stbtt_fontinfo info{};
    float unit = 0;                           // font units to an em of 1
    mutable std::unordered_map<int, float> advances;  // of an em of 1
    std::unordered_map<uint32_t, Glyph> glyphs;       // by letter and size in half pixels
    std::vector<uint8_t> pixels;
    int penX = kWhite + 2, penY = 0, rowH = kWhite + 2;
    bool full = false;

    float advance(int code) const {
        const auto it = advances.find(code);
        if (it != advances.end()) return it->second;
        int adv = 0, left = 0;
        stbtt_GetCodepointHMetrics(&info, code, &adv, &left);
        return advances[code] = static_cast<float>(adv) * unit;
    }
};

Overlay::Overlay() = default;
Overlay::~Overlay() = default;

bool Overlay::init() {
    font_ = std::make_unique<Font>();
    if (!stbtt_InitFont(&font_->info, kIllyriaSerif, 0)) return false;
    font_->unit = stbtt_ScaleForMappingEmToPixels(&font_->info, 1.0f);
    const GLuint vs = compile(GL_VERTEX_SHADER, kVertex), fs = compile(GL_FRAGMENT_SHADER, kFragment);
    if (!vs || !fs) return false;
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    uSize_ = glGetUniformLocation(program_, "uSize");
    uTexture_ = glGetUniformLocation(program_, "uTexture");
    uLetters_ = glGetUniformLocation(program_, "uLetters");
    glGenTextures(1, &sheet_);
    resetSheet();
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, r)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, u)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

// The sheet empty but for its white patch (at the start, and when the sizes asked for have filled it).
void Overlay::resetSheet() {
    Font& f = *font_;
    f.glyphs.clear();
    f.pixels.assign(static_cast<size_t>(kSheet) * kSheet, 0);
    for (int y = 0; y < kWhite; ++y)
        for (int x = 0; x < kWhite; ++x) f.pixels[static_cast<size_t>(y * kSheet + x)] = 255;
    f.penX = kWhite + 2, f.penY = 0, f.rowH = kWhite + 2;
    f.full = false;
    glBindTexture(GL_TEXTURE_2D, sheet_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kSheet, kSheet, 0, GL_RED, GL_UNSIGNED_BYTE, f.pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Overlay::begin(int pixelsW, int pixelsH, float scale) {
    if (font_->full) resetSheet();
    w_ = pixelsW;
    h_ = pixelsH;
    base_ = scale;
    setView(1);
    verts_.clear();
    batches_.clear();
}

void Overlay::quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Colour a, Colour b, Colour d, Colour e) {
    const Vertex va{x0, y0, u0, v0, a.r, a.g, a.b, a.a}, vb{x1, y0, u1, v0, b.r, b.g, b.b, b.a}, vd{x1, y1, u1, v1, d.r, d.g, d.b, d.a}, ve{x0, y1, u0, v1, e.r, e.g, e.b, e.a};
    verts_.insert(verts_.end(), {va, vb, vd, va, vd, ve});
}

namespace {
constexpr float kPatch = static_cast<float>(kWhite) * 0.5f / static_cast<float>(kSheet);  // the middle of the white patch
}

void Overlay::rect(float x, float y, float w, float h, Colour c) { quad(x * scale_, y * scale_, (x + w) * scale_, (y + h) * scale_, kPatch, kPatch, kPatch, kPatch, c, c, c, c); }

void Overlay::shade(float x, float y, float w, float h, Colour top, Colour bottom) {
    quad(x * scale_, y * scale_, (x + w) * scale_, (y + h) * scale_, kPatch, kPatch, kPatch, kPatch, top, top, bottom, bottom);
}

void Overlay::shadeAcross(float x, float y, float w, float h, Colour left, Colour right) {
    quad(x * scale_, y * scale_, (x + w) * scale_, (y + h) * scale_, kPatch, kPatch, kPatch, kPatch, left, right, right, left);
}

void Overlay::triangle(float x0, float y0, Colour a, float x1, float y1, Colour b, float x2, float y2, Colour c) {
    verts_.push_back({x0 * scale_, y0 * scale_, kPatch, kPatch, a.r, a.g, a.b, a.a});
    verts_.push_back({x1 * scale_, y1 * scale_, kPatch, kPatch, b.r, b.g, b.b, b.a});
    verts_.push_back({x2 * scale_, y2 * scale_, kPatch, kPatch, c.r, c.g, c.b, c.a});
}

void Overlay::line(float x0, float y0, float x1, float y1, float thickness, Colour c) {
    const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-4f) return;
    const float nx = -dy / len * thickness * 0.5f, ny = dx / len * thickness * 0.5f;
    triangle(x0 + nx, y0 + ny, c, x1 + nx, y1 + ny, c, x1 - nx, y1 - ny, c);
    triangle(x0 + nx, y0 + ny, c, x1 - nx, y1 - ny, c, x0 - nx, y0 - ny, c);
}

void Overlay::frame(float x, float y, float w, float h, float line, Colour c) {
    rect(x, y, w, line, c);
    rect(x, y + h - line, w, line, c);
    rect(x, y + line, line, h - 2 * line, c);
    rect(x + w - line, y + line, line, h - 2 * line, c);
}

unsigned Overlay::makeImage(const uint8_t* rgba, int w, int h, bool repeats) {
    unsigned id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, repeats ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeats ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeats ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    updateImage(id, rgba, w, h);
    if (repeats) {
        glBindTexture(GL_TEXTURE_2D, id);
        glGenerateMipmap(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    return id;
}

void Overlay::updateImage(unsigned id, const uint8_t* rgba, int w, int h) {
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Overlay::picture(unsigned id) { batches_.push_back({verts_.size(), id}); }

void Overlay::image(unsigned id, float x, float y, float w, float h, Colour c) {
    picture(0);  // what came before: plain
    quad(x * scale_, y * scale_, (x + w) * scale_, (y + h) * scale_, 0, 0, 1, 1, c, c, c, c);
    picture(id);
}

void Overlay::tiled(unsigned id, float x, float y, float w, float h, float tile, Colour c) {
    picture(0);
    quad(x * scale_, y * scale_, (x + w) * scale_, (y + h) * scale_, 0, 0, w / tile, h / tile, c, c, c, c);
    picture(id);
}

float Overlay::width(const std::string& s, float size) const {
    float w = 0;
    for (size_t at = 0; at < s.size();) w += font_->advance(nextLetter(s, at));
    return w * size * kEm;
}

void Overlay::run(float x, float y, const std::string& s, Colour c, float size) {
    Font& f = *font_;
    const float px = std::max(4.0f, std::round(size * kEm * scale_ * 2) / 2);  // (to the half pixel: few sizes on the sheet)
    const uint32_t sizeKey = static_cast<uint32_t>(px * 2);
    const float base = std::round((y + size * kBaseline) * scale_), em = size * kEm * scale_;
    float pen = x * scale_;
    for (size_t at = 0; at < s.size();) {
        const int code = nextLetter(s, at);
        const float adv = f.advance(code) * em;
        if (code == ' ' || code == 0xA0) {
            pen += adv;
            continue;
        }
        const uint32_t key = static_cast<uint32_t>(code) << 12 | std::min(sizeKey, 4095u);
        auto it = f.glyphs.find(key);
        if (it == f.glyphs.end()) {
            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            const float k = f.unit * px;
            stbtt_GetCodepointBitmapBox(&f.info, code, k, k, &x0, &y0, &x1, &y1);
            const int gw = x1 - x0, gh = y1 - y0;
            if (f.penX + gw + 2 > kSheet) f.penX = 0, f.penY += f.rowH, f.rowH = 0;
            if (gw <= 0 || gh <= 0 || f.penY + gh + 2 > kSheet) {
                if (gw > 0) f.full = true;  // (emptied when the next frame begins)
                pen += adv;
                continue;
            }
            stbtt_MakeCodepointBitmap(&f.info, f.pixels.data() + static_cast<size_t>(f.penY * kSheet + f.penX), gw, gh, kSheet, k, k, code);
            glBindTexture(GL_TEXTURE_2D, sheet_);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            // (Row by row out of the sheet's copy: WebGL has GL_UNPACK_ROW_LENGTH too, so one call.)
            glPixelStorei(GL_UNPACK_ROW_LENGTH, kSheet);
            glTexSubImage2D(GL_TEXTURE_2D, 0, f.penX, f.penY, gw, gh, GL_RED, GL_UNSIGNED_BYTE, f.pixels.data() + static_cast<size_t>(f.penY * kSheet + f.penX));
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glBindTexture(GL_TEXTURE_2D, 0);
            constexpr float kTexel = 1.0f / static_cast<float>(kSheet);
            it = f.glyphs.emplace(key, Font::Glyph{static_cast<float>(f.penX) * kTexel, static_cast<float>(f.penY) * kTexel, static_cast<float>(f.penX + gw) * kTexel, static_cast<float>(f.penY + gh) * kTexel,
                                                   static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(gw), static_cast<float>(gh)}).first;
            f.penX += gw + 2;
            f.rowH = std::max(f.rowH, gh + 2);
        }
        const Font::Glyph& g = it->second;
        const float gx = std::round(pen) + g.dx, gy = base + g.dy;
        quad(gx, gy, gx + g.w, gy + g.h, g.u0, g.v0, g.u1, g.v1, c, c, c, c);
        pen += adv;
    }
}

float Overlay::text(float x, float y, const std::string& s, Colour c, float size) {
    if (c.r + c.g + c.b > 260) run(x + std::max(0.8f, size * 0.07f), y + std::max(0.8f, size * 0.07f), s, rgba(0x000000, static_cast<uint8_t>(c.a * 0.8f)), size);
    run(x, y, s, c, size);
    return width(s, size);
}

// Small capitals: each run of small letters as capitals of kSmall, on the same baseline.
float Overlay::titleWidth(const std::string& s, float size) const {
    float w = 0;
    for (size_t at = 0; at < s.size();) {
        const int code = nextLetter(s, at), cap = capital(code);
        w += font_->advance(cap) * size * kEm * (cap != code ? kSmall : 1.0f);
    }
    return w;
}

float Overlay::title(float x, float y, const std::string& s, Colour c, float size) {
    const float d = std::max(1.0f, size * 0.07f);
    for (int pass = 0; pass < 2; ++pass) {
        float pen = x + (pass ? 0 : d);
        const float top = y + (pass ? 0 : d);
        const Colour ink = pass ? c : rgba(0x000000, static_cast<uint8_t>(c.a * 0.85f));
        for (size_t at = 0; at < s.size();) {
            const int code = nextLetter(s, at), cap = capital(code);
            const float k = cap != code ? kSmall : 1.0f;
            std::string one;
            if (cap < 128) one = std::string(1, static_cast<char>(cap));
            else one = {static_cast<char>(0xC0 | cap >> 6), static_cast<char>(0x80 | (cap & 63))};
            run(pen, top + size * (1 - k) * kBaseline, one, ink, size * k);
            pen += font_->advance(cap) * size * kEm * k;
        }
    }
    return titleWidth(s, size);
}

void Overlay::end() {
    if (verts_.empty()) return;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glViewport(0, 0, w_, h_);
    glUseProgram(program_);
    glUniform2f(uSize_, static_cast<float>(w_), static_cast<float>(h_));
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts_.size() * sizeof(Vertex)), verts_.data(), GL_STREAM_DRAW);
    glUniform1i(uTexture_, 0);
    glActiveTexture(GL_TEXTURE0);
    batches_.push_back({verts_.size(), 0});
    size_t from = 0;
    for (const Batch& b : batches_) {
        if (b.end > from) {
            glBindTexture(GL_TEXTURE_2D, b.texture ? b.texture : sheet_);
            glUniform1f(uLetters_, b.texture ? 0.0f : 1.0f);
            glDrawArrays(GL_TRIANGLES, static_cast<GLint>(from), static_cast<GLsizei>(b.end - from));
        }
        from = b.end;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glEnable(GL_DEPTH_TEST);
}

}  // namespace illyria::native
