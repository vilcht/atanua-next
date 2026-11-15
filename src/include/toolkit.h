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
#ifndef TOOLKIT_H
#define TOOLKIT_H

#if defined(_WIN32)
#define WINDOWS_VERSION
#elif defined(__APPLE__)
#define OSX_VERSION
#else
#define LINUX_VERSION
#endif

#ifdef WINDOWS_VERSION
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // needed to get GL stuff to work
#endif

#include <SDL.h>
#include "stb/stb_image.h"
#include "glee/GLee.h"

#ifdef OSX_VERSION
#include <OpenGL/gl.h>
#include <OpenGL/glu.h>
#else
#include <GL/gl.h>
#include <GL/glu.h>
#endif

#ifdef _MSC_VER
#define stricmp _stricmp
#define strdup _strdup
#elif !defined(WINDOWS_VERSION)
#include <strings.h>
#define stricmp(a,b) strcasecmp((a),(b))
#endif

#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "mersennetwister.h"
#include "angelcodefont.h"
#include "fileutils.h"

#ifdef _MSC_VER
#pragma warning(disable:4244) 
#pragma warning(disable:4305) 
#endif

#define USE_BASIC_PARTICLES
#define USE_BASIC_POPUPS


// If you're going to render widgets to the same
// UI from different source files, you can avoid
// ID collisions by defining IMGUI_SRC_ID before
// this define block:
#ifdef IMGUI_SRC_ID
#define GEN_ID ((IMGUI_SRC_ID) + (__LINE__))
#else
#define GEN_ID (__LINE__)
#endif


struct UIState
{
	int mousex;
	int mousey;
	int mousedown;

    float mousedownx;
    float mousedowny;
    int mousedownkeymod;
    int scroll;

	int hotitem;
	int activeitem;

    int lasthotitem;
    int lasthottick;

	int kbditem;
	int keyentered;
	int keymod;
	int keychar;
	
	int lastwidget;
};

extern UIState gUIState;

#ifdef USE_BASIC_PARTICLES
struct Particle
{
    int live;
    float x, y;
    float dirx, diry;  
    int tex;
};

#ifndef MAX_PARTICLES
#define MAX_PARTICLES 2000
#endif

extern Particle particle[];

#endif

#ifdef USE_BASIC_POPUPS
struct Popup
{
    int live;
    float x, y;
    char * text;
};

#ifndef MAX_POPUPS
#define MAX_POPUPS 16
#endif

extern Popup popup[];

#endif

enum keystates
{
    KEY_UP    = 1,
    KEY_DOWN  = 2,
    KEY_LEFT  = 4,
    KEY_RIGHT = 8,
    KEY_FIRE  = 16
};

#ifndef M_PI
#define M_PI 3.1415926535897932384626433832795
#endif

extern MersenneTwister gVisualRand, gPhysicsRand;
// Logical (UI-scaled) size of the drawable area. All UI code works in these units.
extern int gScreenWidth, gScreenHeight;
// Physical size of the drawable area in pixels.
extern int gPixelWidth, gPixelHeight;
// Logical units -> physical pixels.
extern float gUIScale;
// Window coordinates (as reported by mouse events) -> physical pixels.
extern float gWindowPixelScale;
extern SDL_Window *gWindow;

// Scissor rectangle in logical units (GL convention: origin bottom-left).
void setscissor(float x, float y, float w, float h);
void render_perfcounters(ACFont &font);
void render_perfcounters(ACFont *font);
void render_perfcounters(int tex_font);

// UI palette (ARGB)
#define UI_PANEL        0xff1c2026
#define UI_TOOLBAR      0xff22272e
#define UI_BORDER       0xff30363d
#define UI_WIDGET       0xff2b3139
#define UI_WIDGET_HOT   0xff373e48
#define UI_WIDGET_DOWN  0xff2f6fd6
#define UI_ACCENT       0xff3d8bfd
#define UI_TEXT         0xffe6e9ee
#define UI_TEXT_DIM     0xff8b949e
#define UI_TOOLTIP_BG   0xf2262b32

void drawroundrect(float x, float y, float w, float h, float r, int color);
void drawrectoutline(float x, float y, float w, float h, float t, int color);

GLuint load_texture(const char * aFilename, int clamp = 1);
void reload_textures();
SDL_Cursor *load_cursor(const char *aFilename, int hotx, int hoty);
void drawrect(float x, float y, float w, float h, int color);
void drawtexturedrect(int tex, float x, float y, float w, float h, int color);
void quickfont_drawchar(int ch, float x, float y, float w, float h);
void quickfont_drawstring(int tex, char * string, float x, float y, int color, float alpha, float size = 1.0);
void drawsprite(int tex, float x, float y, float w, float h, float alpha = 0.95f);
void spawn_popup(char * text, float x, float y);
void spawn_particle(float x, float y, int tex);
void physics_popups();
void reset_popups();
void reset_particles();

int rect_rect_collide(float x0a, float y0a, float x1a, float y1a, float x0b, float y0b, float x1b, float y1b);
int rect_line_collide(float x0a, float y0a, float x1a, float y1a, float x0b, float y0b, float x1b, float y1b);

void rotate2d(float &x, float &y, float angle);

int imgui_button(int id, ACFont &font, const char *text, float x, float y, float w, float h, int base, int face, int hot, int textcolor);
// Modern flat button: label + optional dimmed hint (shortcut) line; 'toggled' draws it in accent state.
int imgui_toolbutton(int id, const char *text, const char *hint, float x, float y, float w, float h, int toggled, float size = 13.0f);
int imgui_slider(int id, float x, float y, float w, float h, int bg, int thumb, int hot, int max, int &value, int screenful, int keyboardcontrolvalue);
int imgui_textfield(int id, ACFont &font, int x, int y, int w, int h, char *buffer, int maxlen, int base, int face, int hot, int textcolor);
void imgui_prepare();
void imgui_finish();

#endif
