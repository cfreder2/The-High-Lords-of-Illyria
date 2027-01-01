// The film look (shaders.h, "the film look"): with Renderer::kFilm on, a frame is drawn into a texture of its own
// (multisampled, as the window's own framebuffer is), and put on the screen through two small passes: the bright parts
// bloomed at a quarter and an eighth of the size, then the whole graded, its corners darkened and a little grain laid
// over it. Off, the frame goes straight to the screen as it always did. Cosmetic: nothing here touches the simulation.
#include <algorithm>
#include <cmath>
#include <utility>

#include "renderer.h"

namespace illyria::game {

namespace {

void colourTarget(GLuint& fbo, GLuint& tex, int w, int h) {
    if (!fbo) glGenFramebuffers(1, &fbo);
    if (!tex) glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
}

}  // namespace

void Renderer::setFog(const std::vector<uint8_t>& squares, int cols, int rows, float cell, float x, float y) {
    if (squares.empty() || squares.size() < static_cast<size_t>(cols) * static_cast<size_t>(rows)) {
        fogRect_[2] = fogRect_[3] = 0;
        return;
    }
    if (!fogTex_) glGenTextures(1, &fogTex_);
    glBindTexture(GL_TEXTURE_2D, fogTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, cols, rows, 0, GL_RED, GL_UNSIGNED_BYTE, squares.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    fogRect_[0] = x, fogRect_[1] = y;
    fogRect_[2] = 1.0f / (static_cast<float>(cols) * cell), fogRect_[3] = 1.0f / (static_cast<float>(rows) * cell);
}

namespace {
// The other way round (by cofactors, in doubles: a far plane kilometres off eats a float's places).
void inverseOf(const M4& of, float* out) {
    double a[4][8];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 8; ++c) a[r][c] = c < 4 ? of.m[c * 4 + r] : c - 4 == r;
    for (int c = 0; c < 4; ++c) {
        int best = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[best][c])) best = r;
        std::swap(a[c], a[best]);
        const double by = std::fabs(a[c][c]) > 1e-30 ? 1 / a[c][c] : 0;
        for (double& v : a[c]) v *= by;
        for (int r = 0; r < 4; ++r)
            if (r != c) {
                const double k = a[r][c];
                for (int i = 0; i < 8; ++i) a[r][i] -= k * a[c][i];
            }
    }
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[c * 4 + r] = static_cast<float>(a[r][c + 4]);
}
}  // namespace

GLuint Renderer::beginPost(int w, int h) {
    if ((!(features_ & kFilm) && fogRect_[2] <= 0) || w <= 0 || h <= 0 || !bloom_.id || !grade_.id) return screenFbo_;
    if (w != postW_ || h != postH_) {
        postW_ = w;
        postH_ = h;
        GLint most = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &most);
        // Four samples a pixel until the frame is dense already (a retina window at its own resolution, over ~4 million pixels, has four
        // device pixels to each point): then two, which the eye cannot tell, for half the multisampled colour and depth written and read.
        const GLsizei samples = std::min<GLint>(static_cast<long>(w) * h > 4000000L ? 2 : 4, most);
        if (!postFbo_) glGenFramebuffers(1, &postFbo_);
        if (!postColour_) glGenRenderbuffers(1, &postColour_);
        if (!postDepth_) glGenRenderbuffers(1, &postDepth_);
        glBindRenderbuffer(GL_RENDERBUFFER, postColour_);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
        glBindRenderbuffer(GL_RENDERBUFFER, postDepth_);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, postFbo_);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, postColour_);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, postDepth_);
        postOk_ = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        colourTarget(sceneFbo_, sceneTex_, w, h);
        // (How far off each pixel is, for the fog of war: the samples' depth comes down with their colour.)
        if (!sceneDepth_) glGenTextures(1, &sceneDepth_);
        glBindTexture(GL_TEXTURE_2D, sceneDepth_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sceneDepth_, 0);
        postOk_ = postOk_ && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        for (int level = 0; level < 2; ++level)
            for (int k = 0; k < 2; ++k) {
                const int bw = std::max(1, w >> (2 + level)), bh = std::max(1, h >> (2 + level));
                colourTarget(bloomFbo_[level][k], bloomTex_[level][k], bw, bh);
            }
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
    }
    return postOk_ ? postFbo_ : screenFbo_;
}

void Renderer::endPost(double timeSeconds) {
    if (frameFbo_ != postFbo_ || !postFbo_) return;
    const int w = postW_, h = postH_;
    // The samples down to one texture.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, postFbo_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sceneFbo_);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT | (fogRect_[2] > 0 || !bogsNear_.empty() ? GL_DEPTH_BUFFER_BIT : 0), GL_NEAREST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glBindVertexArray(emptyVao_);
    glActiveTexture(GL_TEXTURE0);
    // The bloom: the bright parts at a quarter of the size, blurred across and down; the same again at an eighth.
    glUseProgram(bloom_.id);
    glUniform1i(glGetUniformLocation(bloom_.id, "uScene"), 0);
    const GLint info = glGetUniformLocation(bloom_.id, "uPostInfo"), dir = glGetUniformLocation(bloom_.id, "uPostDir");
    const auto pass = [&](GLuint fbo, GLuint source, int sw, int sh, int tw, int th, float mode, float dx, float dy) {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, tw, th);
        glBindTexture(GL_TEXTURE_2D, source);
        glUniform4f(info, 1.0f / static_cast<float>(sw), 1.0f / static_cast<float>(sh), mode, kBloomFrom);
        glUniform2f(dir, dx, dy);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    };
    const int w4 = std::max(1, w >> 2), h4 = std::max(1, h >> 2), w8 = std::max(1, w >> 3), h8 = std::max(1, h >> 3);
    pass(bloomFbo_[0][0], sceneTex_, w, h, w4, h4, 0, 0, 0);
    pass(bloomFbo_[0][1], bloomTex_[0][0], w4, h4, w4, h4, 1, 1, 0);
    pass(bloomFbo_[0][0], bloomTex_[0][1], w4, h4, w4, h4, 1, 0, 1);
    pass(bloomFbo_[1][0], bloomTex_[0][0], w4, h4, w8, h8, 2, 0, 0);
    pass(bloomFbo_[1][1], bloomTex_[1][0], w8, h8, w8, h8, 1, 1, 0);
    pass(bloomFbo_[1][0], bloomTex_[1][1], w8, h8, w8, h8, 1, 0, 1);
    // The grade, onto the screen.
    glBindFramebuffer(GL_FRAMEBUFFER, screenFbo_);
    glViewport(0, 0, w, h);
    glUseProgram(grade_.id);
    glUniform1i(glGetUniformLocation(grade_.id, "uScene"), 0);
    glUniform1i(glGetUniformLocation(grade_.id, "uBloomNear"), 1);
    glUniform1i(glGetUniformLocation(grade_.id, "uBloomWide"), 2);
    glUniform1f(glGetUniformLocation(grade_.id, "uTime"), static_cast<float>(timeSeconds));
    glUniform4f(glGetUniformLocation(grade_.id, "uPostInfo"), kBloomStrength, kVignette, kGrain, fogLift_);
    glUniform4fv(grade_.mood, 11, moodUniform_);  // the mood's exposure, colour and tints
    glUniform4fv(glGetUniformLocation(grade_.id, "uFogRect"), 1, fogRect_);
    const bool deep = fogRect_[2] > 0 || !bogsNear_.empty();  // (the depth is wanted)
    // (Without a fog both look at the picture itself: another unit may hold a texture of a kind they cannot read, and WebGL
    // then draws nothing.)
    glUniform1i(glGetUniformLocation(grade_.id, "uFogDepth"), deep ? 3 : 0);
    glUniform1i(glGetUniformLocation(grade_.id, "uFogMap"), fogRect_[2] > 0 ? 4 : 0);
    // The bogs' fog, and what it reads: the sun's map, the hollows' floors. (The two maps are given whether or not there is a
    // bog: the program holds their samplers.)
    glUniform1i(glGetUniformLocation(grade_.id, "uBogCount"), static_cast<int>(bogsNear_.size()));
    if (!bogsNear_.empty()) glUniform4fv(glGetUniformLocation(grade_.id, "uBogs"), static_cast<GLsizei>(bogsNear_.size()), bogsNear_[0].data());
    glUniform1f(glGetUniformLocation(grade_.id, "uBogThick"), bogThick_);
    glUniform1i(grade_.features, features_);
    glUniform1i(grade_.shadowMap, 5);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, shadowTex_ ? shadowTex_ : blankShadowTex_);
    glUniform1i(glGetUniformLocation(grade_.id, "uBogLand"), 6);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, bogLandTex_);
    glUniform4fv(grade_.climateRect, 1, climateRect_);
    glUniformMatrix4fv(grade_.lightViewProj, 1, GL_FALSE, lightViewProj_.m);
    glUniform4fv(grade_.shadowInfo, 1, shadowInfo_);
    glUniform2f(grade_.focus, bogFocus_[0], bogFocus_[1]);
    glUniform1i(glGetUniformLocation(grade_.id, "uFireLightCount"), 0);
    if (deep) {
        float back[16];
        inverseOf(frameView_, back);
        glUniformMatrix4fv(glGetUniformLocation(grade_.id, "uFogBack"), 1, GL_FALSE, back);
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, sceneDepth_);
        if (fogRect_[2] > 0) {
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D, fogTex_);
        }
        glActiveTexture(GL_TEXTURE0);
    }
    glActiveTexture(GL_TEXTURE0);  // (the maps above were laid on other units, bog or no bog)
    glBindTexture(GL_TEXTURE_2D, sceneTex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloomTex_[0][0]);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, bloomTex_[1][0]);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glActiveTexture(GL_TEXTURE0);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    frameFbo_ = screenFbo_;
}

}  // namespace illyria::game
