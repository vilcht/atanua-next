/*
Atanua Real-Time Logic Simulator - UI font (TrueType, DPI aware)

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
#include "uifont.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb/stb_truetype.h"

#define FIRST_CHAR 32
#define CHAR_COUNT 95
#define MAX_BAKED 8

struct UIFont::Baked
{
    int mPixelSize;            // rasterized pixel height
    GLuint mTex;
    int mTexW, mTexH;
    float mAscent;             // in pixels
    float mLineGap;            // line advance in pixels
    stbtt_packedchar mChars[CHAR_COUNT];
};

UIFont gUIFont;

UIFont::UIFont()
{
    mTTF = 0;
    mFontInfo = 0;
    mBaked = new Baked[MAX_BAKED];
    mBakedCount = 0;
}

UIFont::~UIFont()
{
    delete[] mBaked;
    delete[] mTTF;
    delete (stbtt_fontinfo*)mFontInfo;
}

int UIFont::load(const char *aFilename)
{
    FILE *f = fopen(aFilename, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *data = new unsigned char[len];
    if (fread(data, 1, len, f) != (size_t)len)
    {
        fclose(f);
        delete[] data;
        return 0;
    }
    fclose(f);

    stbtt_fontinfo *info = new stbtt_fontinfo;
    if (!stbtt_InitFont(info, data, stbtt_GetFontOffsetForIndex(data, 0)))
    {
        delete info;
        delete[] data;
        return 0;
    }
    mTTF = data;
    mFontInfo = info;
    return 1;
}

void UIFont::invalidate()
{
    int i;
    for (i = 0; i < mBakedCount; i++)
        glDeleteTextures(1, &mBaked[i].mTex);
    mBakedCount = 0;
}

UIFont::Baked *UIFont::getbaked(float size)
{
    if (!mTTF)
        return 0;

    int px = (int)floor(size * gUIScale + 0.5f);
    if (px < 6) px = 6;

    int i;
    for (i = 0; i < mBakedCount; i++)
        if (mBaked[i].mPixelSize == px)
            return &mBaked[i];

    if (mBakedCount == MAX_BAKED)
        invalidate();

    Baked &b = mBaked[mBakedCount];
    b.mPixelSize = px;
    b.mTexW = 512;
    b.mTexH = 64;
    while (b.mTexH < px * 12) b.mTexH *= 2;
    if (px > 40) b.mTexW = 1024;

    unsigned char *bitmap = new unsigned char[b.mTexW * b.mTexH];
    stbtt_pack_context pc;
    stbtt_PackBegin(&pc, bitmap, b.mTexW, b.mTexH, 0, 1, NULL);
    // Horizontal oversampling gives smoother subpixel positioning at small sizes.
    stbtt_PackSetOversampling(&pc, px < 24 ? 2 : 1, 1);
    stbtt_PackFontRange(&pc, mTTF, 0, (float)px, FIRST_CHAR, CHAR_COUNT, b.mChars);
    stbtt_PackEnd(&pc);

    stbtt_fontinfo *info = (stbtt_fontinfo*)mFontInfo;
    float sc = stbtt_ScaleForPixelHeight(info, (float)px);
    int ascent, descent, linegap;
    stbtt_GetFontVMetrics(info, &ascent, &descent, &linegap);
    b.mAscent = ascent * sc;
    b.mLineGap = (ascent - descent + linegap) * sc;

    glGenTextures(1, &b.mTex);
    glBindTexture(GL_TEXTURE_2D, b.mTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, b.mTexW, b.mTexH, 0, GL_ALPHA, GL_UNSIGNED_BYTE, bitmap);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    delete[] bitmap;

    mBakedCount++;
    return &b;
}

float UIFont::lineheight(float size)
{
    Baked *b = getbaked(size);
    if (!b) return size;
    return b->mLineGap / gUIScale;
}

void UIFont::metrics(const char *aText, float &w, float &h, float size)
{
    w = 0;
    h = 0;
    Baked *b = getbaked(size);
    if (!b || !aText) return;
    float line = 0;
    int lines = 1;
    for (const char *p = aText; *p; p++)
    {
        if (*p == '\n')
        {
            if (line > w) w = line;
            line = 0;
            lines++;
            continue;
        }
        int c = (unsigned char)*p;
        if (c < FIRST_CHAR || c >= FIRST_CHAR + CHAR_COUNT) c = '?';
        line += b->mChars[c - FIRST_CHAR].xadvance;
    }
    if (line > w) w = line;
    w /= gUIScale;
    h = lines * b->mLineGap / gUIScale;
}

void UIFont::draw(const char *aText, float x, float y, unsigned int color, float size)
{
    Baked *b = getbaked(size);
    if (!b || !aText) return;

    GLboolean blendwason = glIsEnabled(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, b->mTex);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4ub((color >> 16) & 0xff, (color >> 8) & 0xff, color & 0xff, (color >> 24) & 0xff);

    // Work in physical pixels so glyphs land on pixel boundaries.
    float inv = 1.0f / gUIScale;
    float startx = (float)floor(x * gUIScale + 0.5f);
    float px = startx;
    float py = (float)floor(y * gUIScale + 0.5f) + (float)floor(b->mAscent + 0.5f);

    glBegin(GL_QUADS);
    for (const char *p = aText; *p; p++)
    {
        if (*p == '\n')
        {
            px = startx;
            py += (float)floor(b->mLineGap + 0.5f);
            continue;
        }
        int c = (unsigned char)*p;
        if (c < FIRST_CHAR || c >= FIRST_CHAR + CHAR_COUNT) c = '?';
        stbtt_aligned_quad q;
        stbtt_GetPackedQuad(b->mChars, b->mTexW, b->mTexH, c - FIRST_CHAR, &px, &py, &q, 0);
        glTexCoord2f(q.s0, q.t0); glVertex2f(q.x0 * inv, q.y0 * inv);
        glTexCoord2f(q.s1, q.t0); glVertex2f(q.x1 * inv, q.y0 * inv);
        glTexCoord2f(q.s1, q.t1); glVertex2f(q.x1 * inv, q.y1 * inv);
        glTexCoord2f(q.s0, q.t1); glVertex2f(q.x0 * inv, q.y1 * inv);
    }
    glEnd();
    glDisable(GL_TEXTURE_2D);
    if (!blendwason)
        glDisable(GL_BLEND);
}
