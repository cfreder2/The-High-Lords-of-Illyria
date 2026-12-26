#pragma once

// The 2D layer over the frame that every menu and the whole HUD is drawn with, on the desktop and in the browser alike (there
// is no HTML over the game). Rectangles, lines, pictures, and text in the game's own serif (third_party/illyria_serif.h,
// rasterised as it is needed at the size it is shown). The iron and stone of the menus is widgets.h, over this.
// Positions are in points (CSS pixels); the layer scales them to the drawable. setView zooms what follows (the menus are
// laid out on a sheet of their own size and fitted to the window).

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace illyria::native {

struct Colour {
    uint8_t r, g, b, a;
};
constexpr Colour rgba(unsigned hex, uint8_t a = 255) { return {static_cast<uint8_t>(hex >> 16), static_cast<uint8_t>(hex >> 8), static_cast<uint8_t>(hex), a}; }
constexpr Colour faded(Colour c, float k) { return {c.r, c.g, c.b, static_cast<uint8_t>(static_cast<float>(c.a) * k)}; }

class Overlay {
public:
    Overlay();
    ~Overlay();
    bool init();
    // Starts a frame of the drawable's size in pixels; `scale` is pixels a point.
    void begin(int pixelsW, int pixelsH, float scale);
    void setView(float zoom) { zoom_ = zoom, scale_ = base_ * zoom; }  // 1: points as they are
    float zoom() const { return zoom_; }
    void rect(float x, float y, float w, float h, Colour c);
    // A rectangle whose colour runs from the top (left) edge's to the bottom (right) edge's.
    void shade(float x, float y, float w, float h, Colour top, Colour bottom);
    void shadeAcross(float x, float y, float w, float h, Colour left, Colour right);
    void triangle(float x0, float y0, Colour c0, float x1, float y1, Colour c1, float x2, float y2, Colour c2);
    void frame(float x, float y, float w, float h, float line, Colour c);
    void line(float x0, float y0, float x1, float y1, float thickness, Colour c);
    // A picture (RGBA, rows from the top) kept on the card: `image` draws it, tinted, over a rectangle (the minimap's
    // land); `tiled` repeats it, `tile` points a copy (made with `repeats`). Draw order is kept with everything else.
    unsigned makeImage(const uint8_t* rgba, int w, int h, bool repeats = false);
    void updateImage(unsigned id, const uint8_t* rgba, int w, int h);
    void image(unsigned id, float x, float y, float w, float h, Colour tint = {255, 255, 255, 255});
    void tiled(unsigned id, float x, float y, float w, float h, float tile, Colour tint = {255, 255, 255, 255});
    // Text whose capitals stand about `size` points tall, their top at y, left edge at x; returns its width in points. Light
    // letters carry a dark shadow.
    float text(float x, float y, const std::string& s, Colour c, float size = 14);
    float width(const std::string& s, float size = 14) const;
    // The same in small capitals (titles).
    float title(float x, float y, const std::string& s, Colour c, float size);
    float titleWidth(const std::string& s, float size) const;
    void end();

private:
    struct Vertex {
        float x, y;
        float u, v;
        uint8_t r, g, b, a;
    };
    struct Batch {
        size_t end;  // the vertices up to here are drawn with `texture` (0: the letters' sheet, which has a white patch for plain shapes)
        unsigned texture;
    };
    struct Font;
    void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Colour a, Colour b, Colour d, Colour e);
    void picture(unsigned id);  // what follows, up to the next plain shape, is drawn with it
    void run(float x, float y, const std::string& s, Colour c, float size);
    void resetSheet();

    std::unique_ptr<Font> font_;
    unsigned program_ = 0, vao_ = 0, vbo_ = 0, sheet_ = 0;
    int uSize_ = -1, uTexture_ = -1, uLetters_ = -1;
    std::vector<Batch> batches_;
    int w_ = 0, h_ = 0;
    float scale_ = 1, base_ = 1, zoom_ = 1;
    std::vector<Vertex> verts_;
};

}  // namespace illyria::native
