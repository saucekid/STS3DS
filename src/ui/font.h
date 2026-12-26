// Bitmap fonts baked from the game's own faces at the pixel sizes the screens use (tools/bake_fonts.py ->
// romfs:/gfx/fonts<set>.{t3x,bin}). Glyphs are drawn 1:1, outline pass then fill, at whole pixels while the
// text is still, so small text stays sharp, and between them while it moves, so it glides. Order must match FONTS in tools/bake_fonts.py.
#pragma once
#include <citro2d.h>

namespace ui {

enum Font : int { F_TINY, F_SMALL, F_BODY, F_BOLD, F_BIG, F_BANNER, F_CARD, F_TITLE9, F_QUOTE, F_REG, F_LABEL, F_DESC, F_COUNT };

bool fontsLoad(const char* set = "");   // romfs:/gfx/fonts<set>: a script's letters ("" English), in place of the last
void fontsFree();
void textFrame();                        // once a frame, before it is drawn: text that moves is told by it
void textSmooth(bool on);                // text drawn under a scaled view: bilinear
float lineHeight(Font f);
float textWidth(Font f, const char* s);
// The vertical middle of a glyph's ink below the line's top ('0' by default: digits and capitals): to centre text
// on an icon, draw it at y = mid - inkMid(f).
float inkMid(Font f, char c = '0');
// The bottom of a glyph's ink below the line's top: two fonts share a baseline when their tops differ by this.
float inkBottom(Font f, char c = 'H');
// The ring colour drawText uses (rgb; its alpha follows the text's). Default near-black; card titles use the game's
// grey border (cardTitleFont borderColor 0.35).
void setOutlineColor(u32 rgb);
// The ring's alpha as a share of the text's (default 0.85): the game's faint borders (buttonLabelFont's quarter black).
void setOutlineAlpha(float a);
// A drop shadow under drawText's lines (the fill in black at alpha x the text's, off px down-right), for the game's
// fonts that have a shadow and no border; off 0 turns it off. Only the unscaled drawText / drawWrapped paths.
void setShadow(int off, float alpha);
// y is the top of the line. align: 0 left, 1 centre, 2 right. outline: a 1-2 px dark ring (alpha follows col's).
void drawText(Font f, const char* s, float x, float y, float z, u32 col, int align = 0, bool outline = true);
// Scaled about its centre (x, cy): for effects that grow or shrink (turn banners, damage numbers). Not pixel-exact
// while scale != 1.
void drawTextScaled(Font f, const char* s, float x, float cy, float z, u32 col, float scale, bool outline = true);
void drawTextInkCentred(Font f, const char* s, float cx, float cy, float z, u32 col, float scale = 1, bool outline = true);
// Word-wrapped to width w (explicit '\n' too); align applies per line; returns the height used.
float drawWrapped(Font f, const char* s, float x, float y, float w, float z, u32 col, int align = 0, bool outline = true,
                  float lineGap = 0);
// While one lives, text is drawn (and measured) narrower, down to `least` of its width, so that s fits maxW: a language's
// long names. English keeps its sizes (they are laid out to fit).
struct Fit { Fit(Font f, const char* s, float maxW, float least = 0.7f); explicit Fit(float k); ~Fit(); Fit(const Fit&) = delete; };
// Lines drawWrapped would produce.
int wrappedLines(Font f, const char* s, float w);

} // namespace ui
