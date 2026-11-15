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
#ifndef UIFONT_H
#define UIFONT_H

// Crisp UI text. Glyphs are rasterized at the actual physical pixel size
// (logical size * gUIScale) and drawn pixel-aligned, so text stays sharp on
// high DPI displays. All coordinates and sizes are in logical units.
class UIFont
{
public:
    UIFont();
    ~UIFont();
    // Load a .ttf file. Returns 0 on failure (drawing then becomes a no-op).
    int load(const char *aFilename);
    // Drop all baked sizes (call after gUIScale changes).
    void invalidate();
    // Draw text with top-left corner at x,y. Supports '\n'.
    void draw(const char *aText, float x, float y, unsigned int color, float size = 13.0f);
    // Text extents. h is the full height of all lines.
    void metrics(const char *aText, float &w, float &h, float size = 13.0f);
    float lineheight(float size = 13.0f);
    int isloaded() { return mTTF != 0; }

private:
    struct Baked;
    Baked *getbaked(float size);
    unsigned char *mTTF;
    void *mFontInfo;
    Baked *mBaked;
    int mBakedCount;
};

extern UIFont gUIFont;

#endif
