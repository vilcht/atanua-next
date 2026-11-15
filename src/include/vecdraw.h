/*
Atanua Real-Time Logic Simulator
Copyright (c) 2008-2014 Jari Komppa

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.
Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
claim that you wrote the original software. If you use this software
in a product, an acknowledgment in the product documentation would be
appreciated but is not required.

2. Altered source versions must be plainly marked as such, and must not be
misrepresented as being the original software.

3. This notice may not be removed or altered from any source
distribution.
*/
// Vector (geometry based) rendering of line-art chip symbols, so that they
// stay crisp at any zoom level. Shapes are described once in world units
// (relative to the chip's top-left corner), stroked into triangles and
// compiled into a display list. They are only rebuilt when the stroke width
// has to be clamped to stay visible when zoomed far out.
#ifndef VECDRAW_H
#define VECDRAW_H

#include <vector>

// Default stroke width (world units) for symbol outlines and leads.
#define VEC_LINE_WIDTH 0.09f
// Default stroke width for stroked text.
#define VEC_TEXT_WIDTH 0.075f

// Character code used in strings passed to VecShape::text() for the
// "greater than or equal" sign. '~' toggles an overbar (e.g. "~Q", "~EN~").
#define VEC_GE "\x01"

enum VecCap
{
    VECCAP_BUTT = 0,
    VECCAP_ROUND = 1
};

class VecShape
{
public:
    VecShape();
    ~VecShape();

    // Stroke width (world units) and cap/join style for subsequent paths.
    void setStroke(float aWidth, int aRound = 0);

    // Path construction. A moveTo starts a new path.
    void moveTo(float x, float y);
    void lineTo(float x, float y);
    void quadTo(float cx, float cy, float x, float y, int aSegments = 16);
    void cubicTo(float c1x, float c1y, float c2x, float c2y, float x, float y, int aSegments = 20);
    // Arc around (cx,cy), angles in degrees; 0 = +x, 90 = +y (down on screen).
    // Starts a new path if none is open, otherwise continues the current one.
    void arcTo(float cx, float cy, float r, float a0, float a1, int aSegments = 24);
    void close();

    // Convenience primitives (each is its own path).
    void line(float x0, float y0, float x1, float y1);
    void rect(float x, float y, float w, float h);
    void circle(float cx, float cy, float r, int aSegments = 28);
    void ellipse(float cx, float cy, float rx, float ry, int aSegments = 32);

    // Stroked text. x is the left/center/right edge depending on aAlign
    // (-1, 0, 1); y is the vertical center of the capital letters.
    void text(const char *aText, float x, float y, float aCapHeight, int aAlign,
              float aStrokeWidth = VEC_TEXT_WIDTH);
    static float textWidth(const char *aText, float aCapHeight);

    // Draw at offset (x,y) with the given 0xAARRGGBB color.
    void draw(float x, float y, int aColor);

private:
    struct Path
    {
        std::vector<float> mPt;
        int mClosed;
        int mRound;
        float mWidth;
    };
    void endPath();
    void build(float aMinWidth);

    std::vector<Path> mPaths;
    Path mCur;
    int mCurOpen;
    float mWidth;
    int mRound;
    float mThinnest;
    unsigned int mList;
    float mBuiltMin;
};

// Minimum stroke width (world units) that keeps a line ~1px wide at the
// current zoom.
float vec_min_stroke();

// Standard symbol color: light grey on the dark background, black on the
// light ("grey view") background. Matches the look of the old textures.
int vec_symbol_color();

// Logic gate symbols.
enum VecGateKind
{
    VECGATE_AND = 0,
    VECGATE_NAND,
    VECGATE_OR,
    VECGATE_NOR,
    VECGATE_XOR,
    VECGATE_NOT,
    VECGATE_KINDS
};

// Draws a gate symbol (2, 3 or 8 inputs; NOT is always 1) matching the pin
// layouts of the corresponding chips. aUS selects ANSI/US distinctive shapes,
// otherwise IEC rectangular boxes.
void vec_draw_gate(int aKind, int aUS, int aInputs, float x, float y);

// Helpers for boxed symbols (latches, flip-flops, mux...).
#define VEC_LABEL_HEIGHT 0.5f
// Lead from a left-side pin center (0.25, y) to the box edge at x, with an
// optional label inside the box.
void vec_lead_left(VecShape *s, float y, float aBoxX, const char *aLabel);
// Lead from the box edge at x to a right-side pin center (aPinX, y), with an
// optional label inside the box.
void vec_lead_right(VecShape *s, float y, float aBoxX, float aPinX, const char *aLabel);
// Clock input marker (">" on the inside of the left box edge).
void vec_clock_mark(VecShape *s, float aBoxX, float y);

#endif
