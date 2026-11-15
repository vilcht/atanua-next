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
#include "toolkit.h"
#include "vecdraw.h"

extern float gZoomFactor;
extern int gBlackBackground;

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Joins sharper than this (miter length / half width) get a round/bevel join.
#define VEC_MITER_LIMIT 3.0f

float vec_min_stroke()
{
    if (gZoomFactor <= 0)
        return 0;
    return 1.0f / gZoomFactor;
}

int vec_symbol_color()
{
    // The old textures were 192-grey modulated with white / black.
    return gBlackBackground ? 0xffc0c0c0 : 0xff000000;
}

///////////////////////////////////////////////////////////////////////////////
// Stroking

static void push_tri(std::vector<float> &o, float ax, float ay, float bx, float by, float cx, float cy)
{
    o.push_back(ax); o.push_back(ay);
    o.push_back(bx); o.push_back(by);
    o.push_back(cx); o.push_back(cy);
}

// Fan of triangles around (vx,vy) from direction angle a0 to a1 (radians), radius r.
static void push_fan(std::vector<float> &o, float vx, float vy, float r, float a0, float a1)
{
    float da = a1 - a0;
    int steps = (int)ceil(fabs(da) / (float)(M_PI / 8));
    if (steps < 1) steps = 1;
    float px = vx + cos(a0) * r, py = vy + sin(a0) * r;
    int i;
    for (i = 1; i <= steps; i++)
    {
        float a = a0 + da * i / steps;
        float nx = vx + cos(a) * r, ny = vy + sin(a) * r;
        push_tri(o, vx, vy, px, py, nx, ny);
        px = nx; py = ny;
    }
}

static void stroke_path(const std::vector<float> &aPt, int aClosed, int aRound, float hw, std::vector<float> &o)
{
    // Copy, dropping duplicate consecutive points.
    std::vector<float> p;
    int i;
    for (i = 0; i + 1 < (signed)aPt.size(); i += 2)
    {
        int n = p.size();
        if (n >= 2 && fabs(p[n - 2] - aPt[i]) < 1e-5f && fabs(p[n - 1] - aPt[i + 1]) < 1e-5f)
            continue;
        p.push_back(aPt[i]);
        p.push_back(aPt[i + 1]);
    }
    int n = p.size() / 2;
    if (aClosed && n > 2 && fabs(p[0] - p[(n - 1) * 2]) < 1e-5f && fabs(p[1] - p[(n - 1) * 2 + 1]) < 1e-5f)
        n--;
    if (n < 2)
        return;
    if (n < 3)
        aClosed = 0;

    int segs = aClosed ? n : n - 1;
    // Segment unit normals
    std::vector<float> nx(segs), ny(segs);
    for (i = 0; i < segs; i++)
    {
        int j = (i + 1) % n;
        float dx = p[j * 2] - p[i * 2];
        float dy = p[j * 2 + 1] - p[i * 2 + 1];
        float l = sqrt(dx * dx + dy * dy);
        nx[i] = -dy / l;
        ny[i] = dx / l;
    }

    // Per vertex: left/right offset points at the end of the incoming
    // segment (in) and the start of the outgoing segment (out).
    std::vector<float> inL(n * 2), inR(n * 2), outL(n * 2), outR(n * 2);
    for (i = 0; i < n; i++)
    {
        float vx = p[i * 2], vy = p[i * 2 + 1];
        int has_in = aClosed || i > 0;
        int has_out = aClosed || i < n - 1;
        if (!has_in || !has_out)
        {
            int s = has_out ? i : i - 1;
            float ox = nx[s] * hw, oy = ny[s] * hw;
            inL[i * 2] = outL[i * 2] = vx + ox; inL[i * 2 + 1] = outL[i * 2 + 1] = vy + oy;
            inR[i * 2] = outR[i * 2] = vx - ox; inR[i * 2 + 1] = outR[i * 2 + 1] = vy - oy;
            if (aRound)
            {
                // Round cap
                float a = atan2(oy, ox);
                if (has_out)
                    push_fan(o, vx, vy, hw, a, a + (float)M_PI);
                else
                    push_fan(o, vx, vy, hw, a, a - (float)M_PI);
            }
            continue;
        }
        int sa = (i - 1 + segs) % segs, sb = i % segs;
        float mx = nx[sa] + nx[sb], my = ny[sa] + ny[sb];
        float ml = sqrt(mx * mx + my * my);
        float c = 0;
        if (ml > 1e-4f)
        {
            mx /= ml; my /= ml;
            c = mx * nx[sb] + my * ny[sb];
        }
        if (c > 1.0f / VEC_MITER_LIMIT && !(aRound && c < 0.92f))
        {
            float ml2 = hw / c;
            inL[i * 2] = outL[i * 2] = vx + mx * ml2; inL[i * 2 + 1] = outL[i * 2 + 1] = vy + my * ml2;
            inR[i * 2] = outR[i * 2] = vx - mx * ml2; inR[i * 2 + 1] = outR[i * 2 + 1] = vy - my * ml2;
        }
        else
        {
            // Sharp corner: end/start segments squarely and fill the join
            // with a round (or bevel) wedge on both sides.
            inL[i * 2] = vx + nx[sa] * hw; inL[i * 2 + 1] = vy + ny[sa] * hw;
            inR[i * 2] = vx - nx[sa] * hw; inR[i * 2 + 1] = vy - ny[sa] * hw;
            outL[i * 2] = vx + nx[sb] * hw; outL[i * 2 + 1] = vy + ny[sb] * hw;
            outR[i * 2] = vx - nx[sb] * hw; outR[i * 2 + 1] = vy - ny[sb] * hw;
            float a0 = atan2(ny[sa], nx[sa]);
            float a1 = atan2(ny[sb], nx[sb]);
            float da = a1 - a0;
            while (da > M_PI) da -= 2 * (float)M_PI;
            while (da < -M_PI) da += 2 * (float)M_PI;
            push_fan(o, vx, vy, hw, a0, a0 + da);
            push_fan(o, vx, vy, hw, a0 + (float)M_PI, a0 + (float)M_PI + da);
        }
    }

    for (i = 0; i < segs; i++)
    {
        int j = (i + 1) % n;
        push_tri(o, outL[i * 2], outL[i * 2 + 1], outR[i * 2], outR[i * 2 + 1], inL[j * 2], inL[j * 2 + 1]);
        push_tri(o, outR[i * 2], outR[i * 2 + 1], inR[j * 2], inR[j * 2 + 1], inL[j * 2], inL[j * 2 + 1]);
    }
}

///////////////////////////////////////////////////////////////////////////////
// VecShape

VecShape::VecShape()
{
    mCurOpen = 0;
    mWidth = VEC_LINE_WIDTH;
    mRound = 0;
    mThinnest = 1e9f;
    mList = 0;
    mBuiltMin = -1;
}

VecShape::~VecShape()
{
    if (mList)
        glDeleteLists(mList, 1);
}

void VecShape::setStroke(float aWidth, int aRound)
{
    endPath();
    mWidth = aWidth;
    mRound = aRound;
}

void VecShape::endPath()
{
    if (mCurOpen && mCur.mPt.size() >= 4)
    {
        mPaths.push_back(mCur);
        if (mCur.mWidth < mThinnest)
            mThinnest = mCur.mWidth;
    }
    mCur.mPt.clear();
    mCurOpen = 0;
    mBuiltMin = -1;
}

void VecShape::moveTo(float x, float y)
{
    endPath();
    mCur.mClosed = 0;
    mCur.mRound = mRound;
    mCur.mWidth = mWidth;
    mCur.mPt.push_back(x);
    mCur.mPt.push_back(y);
    mCurOpen = 1;
}

void VecShape::lineTo(float x, float y)
{
    if (!mCurOpen)
    {
        moveTo(x, y);
        return;
    }
    mCur.mPt.push_back(x);
    mCur.mPt.push_back(y);
}

void VecShape::quadTo(float cx, float cy, float x, float y, int aSegments)
{
    int n = mCur.mPt.size();
    if (!mCurOpen || n < 2)
    {
        moveTo(x, y);
        return;
    }
    float x0 = mCur.mPt[n - 2], y0 = mCur.mPt[n - 1];
    int i;
    for (i = 1; i <= aSegments; i++)
    {
        float t = (float)i / aSegments, u = 1 - t;
        lineTo(u * u * x0 + 2 * u * t * cx + t * t * x,
               u * u * y0 + 2 * u * t * cy + t * t * y);
    }
}

void VecShape::cubicTo(float c1x, float c1y, float c2x, float c2y, float x, float y, int aSegments)
{
    int n = mCur.mPt.size();
    if (!mCurOpen || n < 2)
    {
        moveTo(x, y);
        return;
    }
    float x0 = mCur.mPt[n - 2], y0 = mCur.mPt[n - 1];
    int i;
    for (i = 1; i <= aSegments; i++)
    {
        float t = (float)i / aSegments, u = 1 - t;
        lineTo(u * u * u * x0 + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * x,
               u * u * u * y0 + 3 * u * u * t * c1y + 3 * u * t * t * c2y + t * t * t * y);
    }
}

void VecShape::arcTo(float cx, float cy, float r, float a0, float a1, int aSegments)
{
    int i;
    for (i = 0; i <= aSegments; i++)
    {
        float a = (float)((a0 + (a1 - a0) * i / aSegments) * M_PI / 180.0);
        float x = cx + cos(a) * r, y = cy + sin(a) * r;
        if (i == 0 && !mCurOpen)
            moveTo(x, y);
        else
            lineTo(x, y);
    }
}

void VecShape::close()
{
    if (mCurOpen)
    {
        mCur.mClosed = 1;
        endPath();
    }
}

void VecShape::line(float x0, float y0, float x1, float y1)
{
    moveTo(x0, y0);
    lineTo(x1, y1);
    endPath();
}

void VecShape::rect(float x, float y, float w, float h)
{
    moveTo(x, y);
    lineTo(x + w, y);
    lineTo(x + w, y + h);
    lineTo(x, y + h);
    close();
}

void VecShape::circle(float cx, float cy, float r, int aSegments)
{
    ellipse(cx, cy, r, r, aSegments);
}

void VecShape::ellipse(float cx, float cy, float rx, float ry, int aSegments)
{
    endPath();
    int i;
    for (i = 0; i < aSegments; i++)
    {
        float a = (float)(2 * M_PI * i / aSegments);
        if (i == 0)
            moveTo(cx + rx, cy);
        else
            lineTo(cx + cos(a) * rx, cy + sin(a) * ry);
    }
    close();
}

void VecShape::build(float aMinWidth)
{
    std::vector<float> tris;
    int i;
    for (i = 0; i < (signed)mPaths.size(); i++)
    {
        float w = mPaths[i].mWidth;
        if (w < aMinWidth)
            w = aMinWidth;
        stroke_path(mPaths[i].mPt, mPaths[i].mClosed, mPaths[i].mRound, w * 0.5f, tris);
    }
    if (!mList)
        mList = glGenLists(1);
    glNewList(mList, GL_COMPILE);
    glBegin(GL_TRIANGLES);
    for (i = 0; i + 1 < (signed)tris.size(); i += 2)
        glVertex2f(tris[i], tris[i + 1]);
    glEnd();
    glEndList();
}

void VecShape::draw(float x, float y, int aColor)
{
    endPath();
    if (mPaths.empty())
        return;

    // Only rebuild if the zoom-dependent clamp actually affects any path.
    float minw = vec_min_stroke();
    float key = minw > mThinnest ? minw : 0;
    if (!mList || key != mBuiltMin)
    {
        build(key);
        mBuiltMin = key;
    }

    GLboolean tex = glIsEnabled(GL_TEXTURE_2D);
    if (tex)
        glDisable(GL_TEXTURE_2D);
    glColor4ub((aColor >> 16) & 0xff, (aColor >> 8) & 0xff, aColor & 0xff, (aColor >> 24) & 0xff);
    glPushMatrix();
    glTranslatef(x, y, 0);
    glCallList(mList);
    glPopMatrix();
    if (tex)
        glEnable(GL_TEXTURE_2D);
}

///////////////////////////////////////////////////////////////////////////////
// Stroke font
//
// Glyphs are described in a cap-height-of-1 space: y=0 is the top of the
// capitals, y=1 the baseline, x grows right from 0 to the advance.
// Commands: M x y, L x y, Q cx cy x y, C c1x c1y c2x c2y x y, Z (close),
// E cx cy rx ry (closed ellipse).

struct VecGlyph
{
    char mChar;
    float mAdvance;
    const char *mPath;
};

static const VecGlyph gVecGlyph[] =
{
    { ' ', 0.35f, "" },
    { '\x01', 0.60f, "M 0.02 0.08 L 0.58 0.38 L 0.02 0.68 M 0.02 0.95 L 0.58 0.95" },
    { '=', 0.60f, "M 0.02 0.36 L 0.58 0.36 M 0.02 0.64 L 0.58 0.64" },
    { '&', 0.80f, "M 0.80 1.0 L 0.28 0.43 C 0.14 0.28 0.16 0.0 0.40 0.0 "
                  "C 0.60 0.0 0.66 0.20 0.56 0.31 C 0.48 0.40 0.36 0.45 0.24 0.53 "
                  "C 0.08 0.63 0.02 0.72 0.04 0.83 C 0.06 0.95 0.18 1.0 0.32 1.0 "
                  "C 0.52 1.0 0.66 0.86 0.74 0.58" },
    { '0', 0.58f, "E 0.29 0.5 0.29 0.5" },
    { '1', 0.52f, "M 0.06 0.20 L 0.30 0.0 L 0.30 1.0 M 0.04 1.0 L 0.52 1.0" },
    { '2', 0.58f, "M 0.04 0.16 C 0.12 0.04 0.22 0.0 0.31 0.0 C 0.48 0.0 0.57 0.11 0.57 0.27 "
                  "C 0.57 0.46 0.40 0.58 0.02 1.0 L 0.58 1.0" },
    { '3', 0.58f, "M 0.03 0.07 C 0.11 0.02 0.20 0.0 0.29 0.0 C 0.46 0.0 0.55 0.10 0.55 0.24 "
                  "C 0.55 0.38 0.44 0.47 0.24 0.47 "
                  "M 0.24 0.47 C 0.47 0.47 0.58 0.58 0.58 0.73 C 0.58 0.90 0.46 1.0 0.27 1.0 "
                  "C 0.16 1.0 0.07 0.97 0.0 0.92" },
    { '4', 0.62f, "M 0.44 1.0 L 0.44 0.0 L 0.0 0.70 L 0.62 0.70" },
    { '5', 0.58f, "M 0.52 0.0 L 0.08 0.0 L 0.05 0.44 C 0.13 0.40 0.21 0.38 0.29 0.38 "
                  "C 0.47 0.38 0.58 0.50 0.58 0.68 C 0.58 0.88 0.46 1.0 0.27 1.0 "
                  "C 0.16 1.0 0.07 0.97 0.0 0.92" },
    { '6', 0.58f, "E 0.30 0.69 0.27 0.31 "
                  "M 0.03 0.69 C 0.03 0.24 0.15 0.0 0.38 0.0 C 0.45 0.0 0.51 0.02 0.55 0.05" },
    { '7', 0.56f, "M 0.0 0.0 L 0.56 0.0 L 0.18 1.0" },
    { 'D', 0.66f, "M 0.0 0.0 L 0.26 0.0 C 0.54 0.0 0.66 0.18 0.66 0.5 C 0.66 0.82 0.54 1.0 0.26 1.0 L 0.0 1.0 Z" },
    { 'E', 0.54f, "M 0.54 0.0 L 0.0 0.0 L 0.0 1.0 L 0.54 1.0 M 0.0 0.48 L 0.50 0.48" },
    { 'G', 0.68f, "M 0.64 0.10 C 0.56 0.03 0.47 0.0 0.38 0.0 C 0.15 0.0 0.02 0.20 0.02 0.5 "
                  "C 0.02 0.80 0.15 1.0 0.38 1.0 C 0.50 1.0 0.60 0.97 0.68 0.90 L 0.68 0.55 L 0.40 0.55" },
    { 'J', 0.36f, "M 0.34 0.0 L 0.34 0.78 C 0.34 0.94 0.26 1.0 0.14 1.0 C 0.08 1.0 0.03 0.99 0.0 0.97" },
    { 'K', 0.60f, "M 0.0 0.0 L 0.0 1.0 M 0.58 0.0 L 0.0 0.58 M 0.20 0.39 L 0.60 1.0" },
    { 'M', 0.76f, "M 0.0 1.0 L 0.0 0.0 L 0.38 0.70 L 0.76 0.0 L 0.76 1.0" },
    { 'N', 0.62f, "M 0.0 1.0 L 0.0 0.0 L 0.62 1.0 L 0.62 0.0" },
    { 'Q', 0.72f, "E 0.36 0.5 0.35 0.5 M 0.44 0.74 L 0.72 1.08" },
    { 'R', 0.62f, "M 0.0 1.0 L 0.0 0.0 L 0.32 0.0 C 0.52 0.0 0.60 0.11 0.60 0.27 "
                  "C 0.60 0.43 0.52 0.53 0.32 0.53 L 0.0 0.53 M 0.30 0.53 L 0.62 1.0" },
    { 'S', 0.58f, "M 0.55 0.07 C 0.47 0.02 0.39 0.0 0.30 0.0 C 0.13 0.0 0.03 0.10 0.03 0.25 "
                  "C 0.03 0.41 0.15 0.46 0.30 0.50 C 0.47 0.54 0.58 0.60 0.58 0.76 "
                  "C 0.58 0.92 0.46 1.0 0.28 1.0 C 0.17 1.0 0.07 0.97 0.0 0.92" },
    { 'T', 0.62f, "M 0.0 0.0 L 0.62 0.0 M 0.31 0.0 L 0.31 1.0" },
    { 'U', 0.62f, "M 0.0 0.0 L 0.0 0.64 C 0.0 0.88 0.12 1.0 0.31 1.0 C 0.50 1.0 0.62 0.88 0.62 0.64 L 0.62 0.0" },
    { 'X', 0.62f, "M 0.0 0.0 L 0.62 1.0 M 0.62 0.0 L 0.0 1.0" },
};

#define VEC_GLYPH_GAP 0.20f

static const VecGlyph *find_glyph(char c)
{
    int i;
    for (i = 0; i < (signed)(sizeof(gVecGlyph) / sizeof(gVecGlyph[0])); i++)
        if (gVecGlyph[i].mChar == c)
            return &gVecGlyph[i];
    return 0;
}

static const char *parse_float(const char *s, float &v)
{
    while (*s == ' ') s++;
    char *e;
    v = (float)strtod(s, &e);
    return e;
}

float VecShape::textWidth(const char *aText, float aCapHeight)
{
    float w = 0;
    int count = 0;
    const char *s;
    for (s = aText; *s; s++)
    {
        const VecGlyph *g = find_glyph(*s);
        if (!g)
            continue;
        if (count)
            w += VEC_GLYPH_GAP;
        w += g->mAdvance;
        count++;
    }
    return w * aCapHeight;
}

void VecShape::text(const char *aText, float x, float y, float aCapHeight, int aAlign, float aStrokeWidth)
{
    float oldw = mWidth;
    int oldround = mRound;
    setStroke(aStrokeWidth, 1);

    float h = aCapHeight;
    float w = textWidth(aText, h);
    float px = x;
    if (aAlign == 0) px = x - w / 2;
    if (aAlign > 0) px = x - w;
    float top = y - h / 2;

    int overbar = 0;
    float barstart = 0, barend = 0;
    int count = 0;
    const char *s;
    for (s = aText; *s; s++)
    {
        if (*s == '~')
        {
            if (overbar && barend > barstart)
                line(barstart, top - 0.22f * h, barend, top - 0.22f * h);
            overbar = !overbar;
            barstart = barend = -1;
            continue;
        }
        const VecGlyph *g = find_glyph(*s);
        if (!g)
            continue;
        if (count)
            px += VEC_GLYPH_GAP * h;
        count++;
        if (overbar)
        {
            if (barstart < 0) barstart = px;
            barend = px + g->mAdvance * h;
        }

        const char *p = g->mPath;
        while (*p)
        {
            while (*p == ' ') p++;
            char cmd = *p;
            if (!cmd) break;
            p++;
            float v[6];
            int argc = 0;
            switch (cmd)
            {
            case 'M': case 'L': argc = 2; break;
            case 'Q': case 'E': argc = 4; break;
            case 'C': argc = 6; break;
            default: argc = 0; break;
            }
            int k;
            for (k = 0; k < argc; k++)
                p = parse_float(p, v[k]);
            // to world
            for (k = 0; k + 1 < argc; k += 2)
            {
                if (cmd == 'E' && k == 2)
                {
                    v[k] *= h; v[k + 1] *= h;
                }
                else
                {
                    v[k] = px + v[k] * h;
                    v[k + 1] = top + v[k + 1] * h;
                }
            }
            switch (cmd)
            {
            case 'M': moveTo(v[0], v[1]); break;
            case 'L': lineTo(v[0], v[1]); break;
            case 'Q': quadTo(v[0], v[1], v[2], v[3], 10); break;
            case 'C': cubicTo(v[0], v[1], v[2], v[3], v[4], v[5], 12); break;
            case 'E': ellipse(v[0], v[1], v[2], v[3], 32); break;
            case 'Z': close(); break;
            }
        }
        endPath();
        px += g->mAdvance * h;
    }
    if (overbar && barend > barstart)
        line(barstart, top - 0.22f * h, barend, top - 0.22f * h);

    setStroke(oldw, oldround);
}

///////////////////////////////////////////////////////////////////////////////
// Logic gate symbols

#define GATE_BUBBLE_R 0.14f

// US OR back curve: quadratic from (1.0,top) via (1.56,cy) to (1.0,bottom).
// The control point sits at mid-height, so y is linear in t.
static float or_back_x(float y, float top, float bottom, float x0)
{
    float t = (y - top) / (bottom - top);
    return x0 + 2 * t * (1 - t) * 0.56f;
}

static void build_gate(VecShape *s, int aKind, int aUS, int aInputs)
{
    float cy = aInputs == 8 ? 2.0f : 1.0f;
    float top = cy - 0.8f, bot = cy + 0.8f;
    int bubble = aKind == VECGATE_NAND || aKind == VECGATE_NOR || aKind == VECGATE_NOT;
    int orish = aKind == VECGATE_OR || aKind == VECGATE_NOR || aKind == VECGATE_XOR;
    int n = aKind == VECGATE_NOT ? 1 : aInputs;

    float iny[8];
    int i;
    if (n == 1) iny[0] = 1.0f;
    if (n == 2) { iny[0] = 0.5f; iny[1] = 1.5f; }
    if (n == 3) { iny[0] = 0.5f; iny[1] = 1.0f; iny[2] = 1.5f; }
    if (n == 8)
        for (i = 0; i < 8; i++)
            iny[i] = 0.2f + 0.5f * i;

    float tip; // right-most point of the body outline (centerline)

    if (aUS)
    {
        if (aKind == VECGATE_NOT)
        {
            s->moveTo(1.2f, top);
            s->lineTo(2.75f, cy);
            s->lineTo(1.2f, bot);
            s->close();
            tip = 2.75f;
        }
        else if (orish)
        {
            s->moveTo(1.0f, top);
            s->lineTo(1.55f, top);
            s->cubicTo(2.2f, top, 2.55f, cy - 0.4f, 2.75f, cy, 24);
            s->cubicTo(2.55f, cy + 0.4f, 2.2f, bot, 1.55f, bot, 24);
            s->lineTo(1.0f, bot);
            s->quadTo(1.56f, cy, 1.0f, top, 24);
            s->close();
            if (aKind == VECGATE_XOR)
            {
                s->moveTo(0.8f, top);
                s->quadTo(1.36f, cy, 0.8f, bot, 24);
            }
            tip = 2.75f;
        }
        else
        {
            s->moveTo(1.2f, top);
            s->lineTo(2.0f, top);
            s->arcTo(2.0f, cy, 0.8f, -90, 90, 36);
            s->lineTo(1.2f, bot);
            s->close();
            tip = 2.8f;
        }

        // Inputs
        for (i = 0; i < n; i++)
        {
            float ty = iny[i];
            if (n == 8)
                ty = cy - 0.62f + i * (1.24f / 7);
            float tx = orish ? or_back_x(ty, top, bot, 1.0f) : 1.2f;
            s->moveTo(0.25f, iny[i]);
            if (n == 8)
                s->lineTo(0.7f, iny[i]);
            s->lineTo(tx, ty);
        }
    }
    else
    {
        float bt = cy - 0.92f, bb = cy + 0.92f;
        s->rect(0.85f, bt, 2.8f - 0.85f, bb - bt);
        tip = 2.8f;
        for (i = 0; i < n; i++)
        {
            float ty = iny[i];
            if (n == 8)
                ty = cy - 0.75f + i * (1.5f / 7);
            s->moveTo(0.25f, iny[i]);
            if (n == 8)
                s->lineTo(0.45f, iny[i]);
            s->lineTo(0.85f, ty);
        }
        float tx = (0.85f + 2.8f) / 2;
        switch (aKind)
        {
        case VECGATE_AND:
        case VECGATE_NAND:
            s->text("&", tx, cy, 0.78f, 0, 0.08f);
            break;
        case VECGATE_OR:
        case VECGATE_NOR:
            s->text(VEC_GE "1", tx, cy, 0.68f, 0, 0.08f);
            break;
        case VECGATE_XOR:
            s->text("=1", tx, cy, 0.68f, 0, 0.08f);
            break;
        case VECGATE_NOT:
            s->text("1", tx, cy, 0.72f, 0, 0.08f);
            break;
        }
    }

    // Output
    float ox = tip;
    if (bubble)
    {
        float bx = 2.8f + GATE_BUBBLE_R;
        s->circle(bx, cy, GATE_BUBBLE_R, 28);
        ox = bx + GATE_BUBBLE_R;
    }
    s->line(ox, cy, 3.75f, cy);
}

void vec_draw_gate(int aKind, int aUS, int aInputs, float x, float y)
{
    static VecShape *cache[VECGATE_KINDS][2][3];
    if (aKind < 0 || aKind >= VECGATE_KINDS)
        return;
    int ii = aInputs == 8 ? 2 : (aInputs == 3 ? 1 : 0);
    int us = aUS ? 1 : 0;
    VecShape *&s = cache[aKind][us][ii];
    if (!s)
    {
        s = new VecShape;
        build_gate(s, aKind, us, aInputs);
    }
    s->draw(x, y, vec_symbol_color());
}

///////////////////////////////////////////////////////////////////////////////
// Boxed symbol helpers

void vec_lead_left(VecShape *s, float y, float aBoxX, const char *aLabel)
{
    s->line(0.25f, y, aBoxX, y);
    if (aLabel && *aLabel)
        s->text(aLabel, aBoxX + 0.2f, y, VEC_LABEL_HEIGHT, -1);
}

void vec_lead_right(VecShape *s, float y, float aBoxX, float aPinX, const char *aLabel)
{
    s->line(aBoxX, y, aPinX, y);
    if (aLabel && *aLabel)
        s->text(aLabel, aBoxX - 0.2f, y, VEC_LABEL_HEIGHT, 1);
}

void vec_clock_mark(VecShape *s, float aBoxX, float y)
{
    s->moveTo(aBoxX, y - 0.24f);
    s->lineTo(aBoxX + 0.4f, y);
    s->lineTo(aBoxX, y + 0.24f);
}
