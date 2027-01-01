// Immediate-mode UI drawing: a list of quads (rectangles, soft shadows, pictures, letters) that a presenter backend
// (OpenGL, Vulkan, Metal, or SDL_Renderer as the fallback) draws on top of the game picture.
// Letters and shapes are vectors: each one is drawn from its outline at exactly the size in pixels at which it is shown, into pages
// that go to the presenter as pictures. Nothing is ever enlarged, so everything is sharp at 720p and at 4K.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

enum UiKind : uint8_t { UI_RECT = 0, UI_GLYPH = 1, UI_SHADOW = 2, UI_IMAGE = 3, UI_GRADIENT = 4 };
// Barlow Condensed medium, bold, extra bold italic (titles, menu rows), semi-bold, extra bold; JetBrains Mono (captions); Graduate, bold (titles); Poppins extra bold (small headings)
enum UiFont : uint8_t { FONT_REGULAR, FONT_BOLD, FONT_DISPLAY, FONT_SEMI, FONT_HEAVY, FONT_MONO, FONT_COLLEGE, FONT_LABEL, UI_FONTS };
struct UiQuad {
    float x, y, w, h;          // pixels (drawable)
    float u0, v0, u1, v1;      // texture coordinates (normalized)
    uint32_t color;            // 0xAARRGGBB
    float radius;              // corner radius (UI_RECT / UI_SHADOW)
    float soft;                // shadow blur size (UI_SHADOW), border width (UI_RECT, 0 = filled), picture number (UI_IMAGE)
    UiKind kind;
    float turn = 0, tx = 0, ty = 0;      // turned by so much (radians, clockwise) around tx, ty
    void spin(float& px, float& py) const { if (turn == 0) return; const float dx = px - tx, dy = py - ty, k = __builtin_cosf(turn), l = __builtin_sinf(turn); px = tx + dx * k - dy * l; py = ty + dx * l + dy * k; }
};
// Coverage of one shape, w x h pixels, exact at the edges. poly(): x, y pairs times k plus an offset; outlines that turn the other way are holes.
struct UiMask {
    int w, h; std::vector<float> a;
    UiMask(int w_, int h_) : w(w_), h(h_), a((size_t)(w_ + 2) * h_, 0.0f) {}
    void line(float x0, float y0, float x1, float y1);
    void poly(const short* xy, int n, float k, float ox, float oy);
    void poly(const std::vector<float>& xy, float k = 1, float ox = 0, float oy = 0);
    void finish(std::vector<uint8_t>& out) const;                   // 0..255
};
struct UiBatch {
    std::vector<UiQuad> q;
    size_t under = 0;          // the first `under` quads are drawn before (under) the game picture, the rest over it
    void clear() { q.clear(); under = 0; }
    void mark_under() { under = q.size(); }
    // colour with its alpha ramped from a0 to a1 across the rectangle (vertical: top to bottom, else left to right)
    void gradient(float x, float y, float w, float h, uint32_t color, float a0, float a1, bool vertical, float radius = 0);
    void rect(float x, float y, float w, float h, uint32_t color, float radius = 0);
    void outline(float x, float y, float w, float h, uint32_t color, float radius, float width);
    void shadow(float x, float y, float w, float h, float radius, float blur, uint32_t color);
    // image set with Presenter::set_ui_image(id, ...): the u/v sub-rectangle drawn into x,y,w,h, tinted by color
    void image(int id, float x, float y, float w, float h, float u0, float v0, float u1, float v1, uint32_t color = 0xffffffffu, float radius = 0);
    // text: returns the advance width. size = the font's em in pixels, y = the top of its line; text_base: y = the line the letters stand on
    float text(float x, float y, const std::string& s, float size, uint32_t color, UiFont font = FONT_REGULAR, float spacing = 0);
    float text_base(float x, float y, const std::string& s, float size, uint32_t color, UiFont font = FONT_REGULAR, float spacing = 0);
    // a vector shape of w x h pixels at x, y (whole pixels). draw() fills the mask, once per name and size.
    void shape(const char* name, float x, float y, int w, int h, uint32_t color, const std::function<void(UiMask&)>& draw);
};
float ui_text_width(const std::string& s, float size, UiFont font = FONT_REGULAR, float spacing = 0);
float ui_line_height(float size);
float ui_cap(float size, UiFont font);           // the height of a capital letter
// letters as a shape in a mask, their pen at x, on the line base (units times ax, ay are pixels); hole: they are cut out of what is there
void ui_outline(UiMask& m, const std::string& s, float size, float x, float base, float ax, float ay, UiFont font, bool hole);
std::string ui_fit(const std::string& s, float maxw, float size, UiFont font = FONT_REGULAR, float spacing = 0);      // cut to a width, with an ellipsis
std::vector<std::string> ui_wrap(const std::string& s, float maxw, float size, UiFont font = FONT_REGULAR);
// word-wrapped text; returns the height used
float ui_text_wrapped(UiBatch& b, float x, float y, float maxw, const std::string& s, float size, uint32_t color, UiFont font = FONT_REGULAR);

// The pages the letters and shapes are drawn into: the presenter's pictures UI_PAGE0 ... The window code hands over the ones that changed.
enum { UI_PAGE0 = 88, UI_PAGES = 8 };            // (the last of kUiImages, present.h)
struct UiPage { int w = 0, h = 0, x = 0, y = 0, row = 0; bool dirty = false; std::vector<uint32_t> px; };
std::vector<UiPage>& ui_pages();
void ui_new_frame(int dw, int dh);               // before drawing: starts new pages when the window's size changed or they are full

// What the presenters load as their font picture: nothing any more, a few white pixels.
struct UiAtlas { int w = 0, h = 0; std::vector<uint8_t> px; int bold_y = 0; };
const UiAtlas& ui_atlas();

inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) { return (uint32_t)a << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | b; }
inline uint32_t with_alpha(uint32_t c, float a) { uint32_t al = (uint32_t)((c >> 24) * (a < 0 ? 0 : a > 1 ? 1 : a)); return (c & 0xffffff) | al << 24; }
