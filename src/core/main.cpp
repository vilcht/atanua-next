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
#include "atanua.h"
#include "atanua_internal.h"
#include "fileutils.h"

#include "basechipfactory.h"
#include "pluginchipfactory.h"

#include "stb/stb_image_write.h"
#include "uifont.h"
#include "tidywires.h"
#include "switchchip.h"
#ifndef _WIN32
#include <unistd.h>
#endif

#define C_MENUBG UI_PANEL
#define C_WIDGETBG UI_PANEL
#define C_WIDGETTHUMB 0xff3a424c
#define C_WIDGETHOT 0xff5b6673

// Sidebar layout (logical units)
#define SIDEBAR_ROW_H 26
#define SIDEBAR_SCROLL_W 10

#define WORLDTOSCREENX(x) ((((x)+gWorldOfsX) * gZoomFactor) + gConfig.mToolkitWidth)
#define WORLDTOSCREENY(y) ((((y)+gWorldOfsY) * gZoomFactor) + 40)

ACFont fn, fn14;

class Box;
vector<BoxLoadQueueItem *> gBoxLoadQueue;
Box *gBoxBeingLoaded = NULL;
vector<char*> gBoxNames;
int gBoxCount = 0;
int gActiveBoxes = 0;

vector<Chip*> gChip;
vector<const char*> gChipName;
vector<Wire*> gWire;
vector<Net*> gNet;
vector<ChipFactory*> gChipFactory;

vector<char *> gAvailableChip[5];

vector<File *> gUndoStack;
vector<File *> gRedoStack;

vector<BoxcacheData> gBoxCache;

vector<Chip*> gMultiSelectChip;
vector<Wire*> gMultiSelectWire;
int gMultiselectDirty = 1;

AtanuaConfig gConfig;
int gVisibleChiplist = 0;

Chip * gNewChip = NULL;
const char * gNewChipName = NULL;
Pin * gWireStartDrag = NULL;
int gKeyState[KEYSTATE_SIZE];

float gWorldOfsX = 0, gWorldOfsY = 0;
float gZoomFactor = 20.0f;
int gDragMode = DRAGMODE_NONE;
int gSnap = 1;
int gLiveWires = 1;
int gBlackBackground = 1;

int gSelectKeyMask;
int gCloneKeyMask;

int gSavePNG = 0;

// ---- command line modes ----------------------------------------------------
// atanua --render out.png [--toggle abc] [--frames N] [--size WxH] design.atanua
// atanua --dump-chips chips.json
int gCliMode = 0;          // set for CLI modes: load prompts auto-continue, messages go to stderr
static int gCliRender = 0;
static char *gCliPNG = NULL;
static char *gCliToggle = NULL;
static int gCliFrames = 90;
static int gCliW = 0, gCliH = 0;
static int gCliFrame = 0;
static int gCliDone = 0;
static char *gCliDump = NULL;
static char *gCliFile = NULL;

char * gSidebarTooltip = NULL;
int gSidebarTooltipId = -1;

SDL_AudioSpec *gAudioSpec = NULL;

SDL_Cursor *cursor_normal, *cursor_drag, *cursor_scissors;

#define AUDIOBUF_SIZE 512
unsigned char gAudioBuffer[AUDIOBUF_SIZE];
int gRecordHead = AUDIOBUF_SIZE/2;
float gPlayHead = 0;
unsigned char *gAudioOut;

void initvideo();
void update_ui_scale(int aForce);

SDL_Cursor *cursor_system_arrow = NULL, *cursor_system_hand = NULL;
int gForceCursorUpdate = 0;

// Short-lived on-screen notification (e.g. UI scale changes)
char gToastText[128] = "";
int gToastTick = 0;

void show_toast(const char *aText)
{
    strncpy(gToastText, aText, sizeof(gToastText) - 1);
    gToastText[sizeof(gToastText) - 1] = 0;
    gToastTick = SDL_GetTicks();
}

// "Tidy wires": one undo step; reports what happened.
void do_tidy()
{
    save_undo();
    int changes = do_tidy_wires();
    build_nets();
    char temp[96];
    if (changes)
        sprintf(temp, "Tidied wires (%d change%s) - Ctrl+Z to revert", changes, changes == 1 ? "" : "s");
    else
        sprintf(temp, "Wires already tidy");
    show_toast(temp);
}

// Convert window coordinates from SDL mouse events to logical UI units.
static int mouse_to_logical(int v)
{
    return (int)floor(v * gWindowPixelScale / gUIScale);
}

static void change_ui_scale(float aMultiplier)
{
    if (aMultiplier < 0.5f) aMultiplier = 0.5f;
    if (aMultiplier > 3.0f) aMultiplier = 3.0f;
    gConfig.mUIScale = aMultiplier;
    update_ui_scale(1);
    char temp[64];
    sprintf(temp, "UI scale %d%%", (int)floor(gUIScale * 100 + 0.5f));
    show_toast(temp);
}

void handle_key(int keysym, int down)
{
    switch(keysym)
    {
    case SDLK_ESCAPE:
        if (down)
        {
            do_cancel();
        }
        break;        
    }
    gKeyState[keystate_index(keysym)] = down;
}

// Emit a thick line segment as a quad (call between glBegin(GL_QUADS)/glEnd()).
static void wire_quad(float x0, float y0, float x1, float y1, float hw)
{
    float dx = x1 - x0, dy = y1 - y0;
    float l = (float)sqrt(dx * dx + dy * dy);
    if (l == 0)
    {
        dx = 1; dy = 0; l = 1;
    }
    // perpendicular, plus a small extension along the wire so joints overlap
    float nx = -dy / l * hw, ny = dx / l * hw;
    float ex = dx / l * hw * 0.5f, ey = dy / l * hw * 0.5f;
    glVertex2f(x0 + nx - ex, y0 + ny - ey);
    glVertex2f(x1 + nx + ex, y1 + ny + ey);
    glVertex2f(x1 - nx + ex, y1 - ny + ey);
    glVertex2f(x0 - nx - ex, y0 - ny - ey);
}

////////////////////////////////////
// Snapping
////////////////////////////////////

// Grid pitch for snapping, in world units.
#define SNAP_PITCH 0.5f
// How close (in logical pixels) a pin must come to another pin's row/column to align to it.
#define SNAP_PIN_PX 8.0f
// Only align to pins within this distance (logical pixels) along the other axis.
#define SNAP_PIN_RANGE_PX 600.0f

// Alignment guide lines to draw this frame: x0,y0,x1,y1 in world units.
float gSnapGuide[2][4];
int gSnapGuideCount = 0;

static float snap_to_pitch(float v)
{
    return (float)floor(v / SNAP_PITCH + 0.5f) * SNAP_PITCH;
}

// Adjust a pending move (movex, movey) of chip c so that it lands snapped.
//
// The grid snap aligns the chip's *rotated* bounding box to the grid (the old
// code snapped the unrotated origin, which put the pins of rotated chips with
// odd dimensions off the grid). On top of that, if one of the chip's pins comes
// within a few pixels of the row or column of another chip's pin, it aligns
// to that pin exactly so the wire between them is perfectly straight.
static void snap_move(Chip *c, float &movex, float &movey)
{
    float tx = c->mRotatedX + movex;
    float ty = c->mRotatedY + movey;
    float corrx = snap_to_pitch(tx) - tx;
    float corry = snap_to_pitch(ty) - ty;

    float tol = SNAP_PIN_PX / gZoomFactor;
    float range = SNAP_PIN_RANGE_PX / gZoomFactor;
    float bestx = tol, besty = tol;
    int foundx = 0, foundy = 0;
    float guidex[4], guidey[4];

    int i, j, k;
    for (j = 0; j < (signed)c->mPin.size(); j++)
    {
        float px = tx + c->mPin[j]->mRotatedX + 0.25f;
        float py = ty + c->mPin[j]->mRotatedY + 0.25f;
        for (i = 0; i < (signed)gChip.size(); i++)
        {
            Chip *o = gChip[i];
            if (o == c || o->mBox != 0)
                continue;
            // chips moving together with this one can't serve as anchors
            if (c->mMultiSelectState && o->mMultiSelectState)
                continue;
            // quick reject on the chip's bounds
            if (o->mRotatedX - range > px || o->mRotatedX + o->mRotatedW + range < px ||
                o->mRotatedY - range > py || o->mRotatedY + o->mRotatedH + range < py)
                continue;
            for (k = 0; k < (signed)o->mPin.size(); k++)
            {
                float qx = o->mRotatedX + o->mPin[k]->mRotatedX + 0.25f;
                float qy = o->mRotatedY + o->mPin[k]->mRotatedY + 0.25f;
                float dx = qx - px;
                float dy = qy - py;
                if (fabs(dx) < fabs(bestx) && fabs(dy) < range && fabs(dy) > 0.01f)
                {
                    bestx = dx;
                    foundx = 1;
                    guidex[0] = qx; guidex[1] = qy; guidex[2] = qx; guidex[3] = py;
                }
                if (fabs(dy) < fabs(besty) && fabs(dx) < range && fabs(dx) > 0.01f)
                {
                    besty = dy;
                    foundy = 1;
                    guidey[0] = qx; guidey[1] = qy; guidey[2] = px; guidey[3] = qy;
                }
            }
        }
    }

    if (foundx) corrx = bestx;
    if (foundy) corry = besty;

    // Guides are drawn from the anchor pin to where the moved pin ends up.
    gSnapGuideCount = 0;
    if (foundx)
    {
        guidex[3] += corry;
        memcpy(gSnapGuide[gSnapGuideCount++], guidex, sizeof(guidex));
    }
    if (foundy)
    {
        guidey[2] += corrx;
        memcpy(gSnapGuide[gSnapGuideCount++], guidey, sizeof(guidey));
    }

    movex += corrx;
    movey += corry;
}

// Put a chip back on the grid (e.g. after rotating it about its center).
static void snap_chip_to_grid(Chip *c)
{
    // Exact ties (chips whose width and height differ by an odd quarter) round up on
    // even and down on odd rotations, so rotating a full turn returns to the start
    // instead of walking across the grid.
    float bias = (c->mAngleIn90DegreeSteps & 1) ? -0.001f : 0.001f;
    c->mX += snap_to_pitch(c->mRotatedX + bias) - c->mRotatedX;
    c->mY += snap_to_pitch(c->mRotatedY + bias) - c->mRotatedY;
    c->rotate(c->mAngleIn90DegreeSteps);
}

void do_rotate()
{
    if (IS_CHIP_ID(gUIState.kbditem))
    {
        int id = GET_CHIP_ID(gUIState.kbditem);
        save_undo();
        gChip[id]->mAngleIn90DegreeSteps++;
        gChip[id]->mAngleIn90DegreeSteps &= 0x03;
        gChip[id]->rotate(gChip[id]->mAngleIn90DegreeSteps);
        if (gSnap)
            snap_chip_to_grid(gChip[id]);
    }
}

////////////////////////////////////
// Wire routing helpers
////////////////////////////////////

// Set once a mouse drag has recorded its undo step (reset when the button is released).
int gMoveUndoSaved = 0;

// How close (logical pixels) the mouse must be to a wire to pick it.
#define WIRE_PICK_PX 5.0f

static float wire_pick_tolerance()
{
    float t = WIRE_PICK_PX / gZoomFactor;
    return t > gConfig.mLinePickTolerance ? t : gConfig.mLinePickTolerance;
}

static void pin_center(Pin *p, float &x, float &y)
{
    x = p->mHost->mRotatedX + p->mRotatedX + 0.25f;
    y = p->mHost->mRotatedY + p->mRotatedY + 0.25f;
}

// Index of the (foreground) wire under the given world position, or -1.
static int wire_at(float wx, float wy)
{
    int i, best = -1;
    float bestd = wire_pick_tolerance();
    for (i = 0; i < (signed)gWire.size(); i++)
    {
        if (gWire[i]->mBox != 0)
            continue;
        float ax, ay, bx, by;
        pin_center(gWire[i]->mFirst, ax, ay);
        pin_center(gWire[i]->mSecond, bx, by);
        float d = line_point_distance(wx, wy, ax, ay, bx, by);
        if (d < bestd)
        {
            bestd = d;
            best = i;
        }
    }
    return best;
}

// Closest point on wire 'aWire' to (wx, wy); snapped along the wire when it is axis aligned.
static void wire_closest_point(int aWire, float wx, float wy, float &ox, float &oy)
{
    float ax, ay, bx, by;
    pin_center(gWire[aWire]->mFirst, ax, ay);
    pin_center(gWire[aWire]->mSecond, bx, by);
    float dx = bx - ax, dy = by - ay;
    float l2 = dx * dx + dy * dy;
    float t = l2 > 0 ? ((wx - ax) * dx + (wy - ay) * dy) / l2 : 0;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    ox = ax + dx * t;
    oy = ay + dy * t;
    if (gSnap)
    {
        if (fabs(dy) < 0.001f) ox = snap_to_pitch(ox);
        if (fabs(dx) < 0.001f) oy = snap_to_pitch(oy);
    }
}

// Alignment guides for the bend point preview (x0,y0,x1,y1 in world units).
float gBendGuide[2][4];
int gBendGuideCount = 0;

// Where a bend point dropped at (wx, wy) would go.
// - Normally: on the grid, and lined up with the pin the wire comes from when close.
// - With Shift held: lined up pin-to-pin with any nearby pin's row and/or column
//   (no grid), so cable runs line up exactly with the pins they lead to.
static void wire_bend_target(float wx, float wy, float &ox, float &oy)
{
    ox = wx;
    oy = wy;
    gBendGuideCount = 0;
    if (!gWireStartDrag)
        return;

    float sx, sy;
    pin_center(gWireStartDrag, sx, sy);

    if (gUIState.keymod & KMOD_SHIFT)
    {
        float tol = 20.0f / gZoomFactor;
        float range = 600.0f / gZoomFactor;
        float bestx = tol, besty = tol;
        int foundx = 0, foundy = 0;
        float ax = 0, ay = 0, bx = 0, by = 0; // anchor pins for x / y alignment
        int i, k;
        for (i = 0; i < (signed)gChip.size(); i++)
        {
            Chip *c = gChip[i];
            if (c->mBox != 0)
                continue;
            if (c->mRotatedX - range > wx || c->mRotatedX + c->mRotatedW + range < wx ||
                c->mRotatedY - range > wy || c->mRotatedY + c->mRotatedH + range < wy)
                continue;
            for (k = 0; k < (signed)c->mPin.size(); k++)
            {
                float px, py;
                pin_center(c->mPin[k], px, py);
                // ties are broken in favour of the pin the wire starts from
                float bias = c->mPin[k] == gWireStartDrag ? 0.0001f : 0;
                if (fabs(px - wx) - bias < fabs(bestx) && fabs(py - wy) < range)
                {
                    bestx = px - wx;
                    foundx = 1;
                    ax = px; ay = py;
                }
                if (fabs(py - wy) - bias < fabs(besty) && fabs(px - wx) < range)
                {
                    besty = py - wy;
                    foundy = 1;
                    bx = px; by = py;
                }
            }
        }
        if (foundx) ox = wx + bestx;
        if (foundy) oy = wy + besty;
        if (foundx)
        {
            gBendGuide[gBendGuideCount][0] = ax; gBendGuide[gBendGuideCount][1] = ay;
            gBendGuide[gBendGuideCount][2] = ox; gBendGuide[gBendGuideCount][3] = oy;
            gBendGuideCount++;
        }
        if (foundy)
        {
            gBendGuide[gBendGuideCount][0] = bx; gBendGuide[gBendGuideCount][1] = by;
            gBendGuide[gBendGuideCount][2] = ox; gBendGuide[gBendGuideCount][3] = oy;
            gBendGuideCount++;
        }
        return;
    }

    if (!gSnap)
        return;
    ox = snap_to_pitch(wx);
    oy = snap_to_pitch(wy);
    float tol = 12.0f / gZoomFactor;
    if (tol < 0.3f) tol = 0.3f;
    if (fabs(wx - sx) < tol) ox = sx;
    if (fabs(wy - sy) < tol) oy = sy;
}

// Create a free-standing connection pin centered at (cx, cy) and return its pin.
static Pin *create_connection_pin(float cx, float cy)
{
    Chip *newpin = gChipFactory[0]->build("Connection Pin");
    gChip.push_back(newpin);
    gChipName.push_back("Connection Pin");
    newpin->mX = cx - newpin->mW / 2;
    newpin->mY = cy - newpin->mH / 2;
    newpin->rotate(0);
    return newpin->mPin[0];
}

// Split wire 'aWire' with a connection pin at (cx, cy) and return the new pin.
static Pin *insert_wire_junction(int aWire, float cx, float cy)
{
    Pin *junction = create_connection_pin(cx, cy);
    Pin *second = gWire[aWire]->mSecond;
    gWire[aWire]->mSecond = junction;
    add_wire(junction, second);
    return junction;
}

// Undo step for keyboard nudges; a burst of arrow presses counts as one step.
static void save_undo_for_keyboard_move()
{
    static int lasttick = -100000;
    int tick = SDL_GetTicks();
    if (tick - lasttick > 1000)
        save_undo();
    lasttick = tick;
}


void do_screengrab()
{
	FILE * f = NULL;
	char tempname[256];
	int i = 0;
	do
	{
		if (f) fclose(f);
		i++;
		sprintf(tempname, "atanua%03d.png", i);
		f = fopen(tempname, "rb");
	}
	while(f);

	int x0 = (int)floor(gConfig.mToolkitWidth * gUIScale + 0.5f);
	int y0 = (int)floor(40 * gUIScale + 0.5f);
	int w = gPixelWidth - x0;
	int h = gPixelHeight - y0;
	if (w <= 0 || h <= 0)
		return;
	
	char * data = new char[w*h*4];
	char * flipdata = new char[w*h*4];
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(x0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data);
	
	for (i = 0; i < h; i++)
		memcpy(flipdata+(h-i-1)*w*4,data+i*w*4,w*4);

	if (gCliRender && gCliPNG)
	{
		// --render: crop to the drawing (anything brighter than the grid) plus a margin
		int minx = w, miny = h, maxx = -1, maxy = -1, x, y;
		for (y = 0; y < h; y++)
			for (x = 0; x < w; x++)
			{
				unsigned char *px = (unsigned char*)flipdata + (y * w + x) * 4;
				if (px[0] > 110 || px[1] > 110 || px[2] > 110)
				{
					if (x < minx) minx = x;
					if (x > maxx) maxx = x;
					if (y < miny) miny = y;
					if (y > maxy) maxy = y;
				}
			}
		if (maxx < 0) { minx = 0; miny = 0; maxx = w - 1; maxy = h - 1; }
		int m = 24;
		minx = minx - m < 0 ? 0 : minx - m;
		miny = miny - m < 0 ? 0 : miny - m;
		maxx = maxx + m >= w ? w - 1 : maxx + m;
		maxy = maxy + m >= h ? h - 1 : maxy + m;
		int cw = maxx - minx + 1, ch = maxy - miny + 1;
		char *crop = new char[cw * ch * 4];
		for (y = 0; y < ch; y++)
			memcpy(crop + y * cw * 4, flipdata + ((miny + y) * w + minx) * 4, cw * 4);
		if (!stbi_write_png(gCliPNG, cw, ch, 4, crop, cw * 4))
			fprintf(stderr, "atanua: could not write '%s'\n", gCliPNG);
		else
			printf("atanua: wrote %s (%dx%d)\n", gCliPNG, cw, ch);
		fflush(stdout);
		delete[] crop;
		delete[] data;
		delete[] flipdata;
		return;
	}

	stbi_write_png(tempname,w,h,4,flipdata,w*4);
	delete[] data;
	delete[] flipdata;

	char tempout[512];
	sprintf(tempout, "%s saved.", tempname);

	okcancel(tempout);
}

void process_events()
{
    SDL_Event event;

    while (SDL_PollEvent(&event))
    {
        switch (event.type)
        {
        case SDL_KEYDOWN:
            handle_key(event.key.keysym.sym, 1);
            // If a key is pressed, report it to the widgets
            gUIState.keyentered = event.key.keysym.sym;
            gUIState.keymod = event.key.keysym.mod;
            if (event.key.keysym.sym == SDLK_LCTRL) gUIState.keymod |= KMOD_LCTRL;
            if (event.key.keysym.sym == SDLK_RCTRL) gUIState.keymod |= KMOD_RCTRL;
            if (event.key.keysym.sym == SDLK_LSHIFT) gUIState.keymod |= KMOD_LSHIFT;
            if (event.key.keysym.sym == SDLK_RSHIFT) gUIState.keymod |= KMOD_RSHIFT;
            if (event.key.keysym.sym == SDLK_LALT) gUIState.keymod |= KMOD_LALT;
            if (event.key.keysym.sym == SDLK_RALT) gUIState.keymod |= KMOD_RALT;

            // Alias for 'del', as accessing it may be difficult on laptops etc.
            if (event.key.keysym.sym == SDLK_d &&
                event.key.keysym.mod & KMOD_CTRL)
                gUIState.keyentered = SDLK_DELETE;

            // Text arrives through SDL_TEXTINPUT; return is delivered here as a
            // character since some widgets (labels) accept newlines.
            if (event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER)
                gUIState.keychar = '\r';

            // UI scale: ctrl +, ctrl -, ctrl 0
            if (event.key.keysym.mod & KMOD_CTRL)
            {
                if (event.key.keysym.sym == SDLK_EQUALS || event.key.keysym.sym == SDLK_PLUS || event.key.keysym.sym == SDLK_KP_PLUS)
                    change_ui_scale(gConfig.mUIScale + 0.125f);
                if (event.key.keysym.sym == SDLK_MINUS || event.key.keysym.sym == SDLK_KP_MINUS)
                    change_ui_scale(gConfig.mUIScale - 0.125f);
                if (event.key.keysym.sym == SDLK_0)
                    change_ui_scale(1.0f);
                if (event.key.keysym.sym == SDLK_EQUALS || event.key.keysym.sym == SDLK_PLUS || event.key.keysym.sym == SDLK_KP_PLUS ||
                    event.key.keysym.sym == SDLK_MINUS || event.key.keysym.sym == SDLK_KP_MINUS || event.key.keysym.sym == SDLK_0)
                    gUIState.keyentered = 0;
            }
            // Undo / redo act on key press (and repeat while held), like other editors.
            if (event.key.keysym.sym == SDLK_z &&
                event.key.keysym.mod & KMOD_GUI)
                do_undo();
            if (event.key.keysym.sym == SDLK_z &&
                event.key.keysym.mod & KMOD_CTRL &&
                !(event.key.keysym.mod & (KMOD_SHIFT | KMOD_ALT)))
                do_undo();
            if (event.key.keysym.sym == SDLK_BACKSPACE &&
                event.key.keysym.mod & KMOD_ALT &&
                !(event.key.keysym.mod & KMOD_SHIFT))
                do_undo();
            if (event.key.keysym.sym == SDLK_y &&
                event.key.keysym.mod & KMOD_GUI)
                do_redo();
            if (event.key.keysym.sym == SDLK_y &&
                event.key.keysym.mod & KMOD_CTRL)
                do_redo();
            if (event.key.keysym.sym == SDLK_z &&
                event.key.keysym.mod & KMOD_CTRL &&
                event.key.keysym.mod & KMOD_SHIFT)
                do_redo();
            if (event.key.keysym.sym == SDLK_z &&
                event.key.keysym.mod & KMOD_CTRL &&
                event.key.keysym.mod & KMOD_ALT)
                do_redo();
            if (event.key.keysym.sym == SDLK_BACKSPACE &&
                event.key.keysym.mod & KMOD_ALT &&
                event.key.keysym.mod & KMOD_SHIFT)
                do_redo();
            break;
        case SDL_TEXTINPUT:
            // accept plain ASCII as character input
            if (event.text.text[0] != 0 && (event.text.text[0] & 0x80) == 0)
                gUIState.keychar = event.text.text[0];
            break;
        case SDL_KEYUP:
            gUIState.keymod = event.key.keysym.mod;
            handle_key(event.key.keysym.sym, 0);
            if (event.key.keysym.sym == SDLK_s &&
                event.key.keysym.mod & KMOD_CTRL)
                do_savedialog();
            if (event.key.keysym.sym == SDLK_l &&
                event.key.keysym.mod & KMOD_CTRL)
                do_loaddialog();
            if (event.key.keysym.sym == SDLK_m &&
                event.key.keysym.mod & KMOD_CTRL)
                do_loaddialog(1);
            if (event.key.keysym.sym == SDLK_b &&
                event.key.keysym.mod & KMOD_CTRL)
                do_loaddialog(2);
            if (event.key.keysym.sym == SDLK_n &&
                event.key.keysym.mod & KMOD_CTRL)
                do_resetdialog();
            if (event.key.keysym.sym == SDLK_h &&
                event.key.keysym.mod & KMOD_CTRL)
                do_home();
            if (event.key.keysym.sym == SDLK_e &&
                event.key.keysym.mod & KMOD_CTRL)
                do_zoomext();
            if (event.key.keysym.sym == SDLK_p &&
                event.key.keysym.mod & KMOD_CTRL)
            {
                gSnap = !gSnap;
                show_toast(gSnap ? "Snap on" : "Snap off");
            }
            if (event.key.keysym.sym == SDLK_w &&
                event.key.keysym.mod & KMOD_CTRL)
                gLiveWires = !gLiveWires;
            if (event.key.keysym.sym == SDLK_r &&
                event.key.keysym.mod & KMOD_CTRL)
                do_rotate();
            if (event.key.keysym.sym == SDLK_o &&
                event.key.keysym.mod & KMOD_CTRL)
            {
                save_undo();
                do_optimize_box(0);
            }
            if (event.key.keysym.sym == SDLK_g &&
                event.key.keysym.mod & KMOD_CTRL)
                gSavePNG = 1;
            if (event.key.keysym.sym == SDLK_t &&
                event.key.keysym.mod & KMOD_CTRL)
                do_tidy();
            break;
        case SDL_MOUSEMOTION:
            gUIState.mousex = mouse_to_logical(event.motion.x);
            gUIState.mousey = mouse_to_logical(event.motion.y);
            break;
        case SDL_MOUSEBUTTONDOWN:
            gUIState.mousex = mouse_to_logical(event.button.x);
            gUIState.mousey = mouse_to_logical(event.button.y);
            if (event.button.button == SDL_BUTTON_LEFT)
            {
                gUIState.mousedown = 1;
                gUIState.mousedownx = gUIState.mousex;
                gUIState.mousedowny = gUIState.mousey;
                gUIState.mousedownkeymod = gUIState.keymod;
            }
            if (event.button.button == SDL_BUTTON_RIGHT)
            {
                do_cancel();
            }
            break;
        case SDL_MOUSEWHEEL:
            {
                int dir = event.wheel.y;
                if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
                    dir = -dir;
                if (dir > 0) gUIState.scroll = +1;
                if (dir < 0) gUIState.scroll = -1;
            }
            break;
        case SDL_MOUSEBUTTONUP:
            gUIState.mousex = mouse_to_logical(event.button.x);
            gUIState.mousey = mouse_to_logical(event.button.y);
            if (event.button.button == SDL_BUTTON_LEFT)
                gUIState.mousedown = 0;
            break;
        case SDL_QUIT:
            SDL_Quit();
            exit(0);
            break;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                event.window.event == SDL_WINDOWEVENT_RESIZED ||
                event.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED ||
                event.window.event == SDL_WINDOWEVENT_MOVED)
            {
                update_ui_scale(0);
            }
            break;
        case SDL_DROPFILE:
            if (event.drop.file)
            {
#ifdef WINDOWS_VERSION
                wchar_t wide[1024];
                char ansi[1024];
                if (MultiByteToWideChar(CP_UTF8, 0, event.drop.file, -1, wide, 1024) > 0 &&
                    WideCharToMultiByte(CP_ACP, 0, wide, -1, ansi, 1024, NULL, NULL) > 0)
                    do_loaddialog(0, ansi);
#else
                do_loaddialog(0, event.drop.file);
#endif
                SDL_free(event.drop.file);
            }
            break;
        }
    }
}

int getChipIdForPad(Pin *p)
{
    int k, l;
    for (k = 0; k < (signed)gChip.size(); k++)
    {
        for (l = 0; l < (signed)gChip[k]->mPin.size(); l++)
        {
            if (gChip[k]->mPin[l] == p)
            {
                return CHIP_ID(l+1, k);
            }
        }
    }
    return 0;
}

int split_wire(int aDoSplit)
{
    float worldmousex = ((gUIState.mousex - gConfig.mToolkitWidth) / gZoomFactor) - gWorldOfsX;
    float worldmousey = ((gUIState.mousey - 40) / gZoomFactor) - gWorldOfsY;
    float pos1[2], pos2[2], pos3[2];
    int wireid;
    if (aDoSplit)
        wireid = GET_WIRE_ID(gUIState.activeitem);
    else
        wireid = GET_WIRE_ID(gUIState.hotitem);
    pos1[0] = gWire[wireid]->mFirst->mHost->mRotatedX + gWire[wireid]->mFirst->mRotatedX + 0.25;
    pos1[1] = gWire[wireid]->mFirst->mHost->mRotatedY + gWire[wireid]->mFirst->mRotatedY + 0.25;
    pos2[0] = gWire[wireid]->mSecond->mHost->mRotatedX + gWire[wireid]->mSecond->mRotatedX + 0.25;
    pos2[1] = gWire[wireid]->mSecond->mHost->mRotatedY + gWire[wireid]->mSecond->mRotatedY + 0.25;
    pos1[0] = WORLDTOSCREENX(pos1[0]);
    pos1[1] = WORLDTOSCREENY(pos1[1]);
    pos2[0] = WORLDTOSCREENX(pos2[0]);
    pos2[1] = WORLDTOSCREENY(pos2[1]);
    if (aDoSplit)
    {
        pos3[0] = gUIState.mousedownx;
        pos3[1] = gUIState.mousedowny;
    }
    else
    {
        pos3[0] = gUIState.mousex;
        pos3[1] = gUIState.mousey;
    }

    float wirelen = sqrt((pos1[0]-pos2[0])*(pos1[0]-pos2[0]) + (pos1[1]-pos2[1])*(pos1[1]-pos2[1]));
    float p1dist = sqrt((pos1[0]-pos3[0])*(pos1[0]-pos3[0]) + (pos1[1]-pos3[1])*(pos1[1]-pos3[1]));
    float p2dist = sqrt((pos2[0]-pos3[0])*(pos2[0]-pos3[0]) + (pos2[1]-pos3[1])*(pos2[1]-pos3[1]));
        
    if (p1dist < wirelen * gConfig.mLineEndTolerance)
    {
        if (!aDoSplit) return 0;
        // start new line from pin 1
        gDragMode = DRAGMODE_WIRE;
        gWireStartDrag = gWire[wireid]->mFirst;
        gUIState.activeitem = getChipIdForPad(gWireStartDrag);
    }
    else
    if (p2dist < wirelen * gConfig.mLineEndTolerance)
    {
        if (!aDoSplit) return 0;
        // start new line from pin 2
        gDragMode = DRAGMODE_WIRE;
        gWireStartDrag = gWire[wireid]->mSecond;
        gUIState.activeitem = getChipIdForPad(gWireStartDrag);
    }
    else
    {
        if (!aDoSplit) return 1;
        // do the split
        save_undo();
        gMoveUndoSaved = 1;
        Chip *newpin = gChipFactory[0]->build("Connection Pin");
        gChip.push_back(newpin);
        gChipName.push_back("Connection Pin");        
        newpin->mX = worldmousex-0.5;
        newpin->mY = worldmousey-0.5;
        newpin->rotate(0);
        gUIState.mousedownx = gUIState.mousex;
        gUIState.mousedowny = gUIState.mousey;
        Pin *second = gWire[wireid]->mSecond;
        gWire[wireid]->mSecond = newpin->mPin[0];
        add_wire(newpin->mPin[0], second);
        gUIState.activeitem = CHIP_ID(0, gChip.size() - 1);
    }
    return 0;
}


void multiselect_active()
{
    if (IS_CHIP_ID(gUIState.kbditem))
    {
        int id = GET_CHIP_ID(gUIState.kbditem);
        if (gChip[id]->mMultiSelectState == 0)
        {
            gMultiSelectChip.push_back(gChip[id]);
            gChip[id]->mMultiSelectState = 1;
        }
    }

    if (IS_WIRE_ID(gUIState.kbditem))
    {
        int id = GET_WIRE_ID(gUIState.kbditem);
        if (gWire[id]->mMultiSelectState == 0)
        {
            gMultiSelectWire.push_back(gWire[id]);
            gWire[id]->mMultiSelectState = 1;
        }
    }
}

void move_chip(Chip *c, int charcode)
{
	switch (charcode)
    {
    case SDLK_LEFT:
        c->mX-=0.5;
        break;
    case SDLK_RIGHT:
        c->mX+=0.5;
        break;
    case SDLK_UP:
        c->mY-=0.5;
        break;
    case SDLK_DOWN:
        c->mY+=0.5;
        break;
    }
    c->rotate(c->mAngleIn90DegreeSteps);
}

void do_build_nets();

static float toolbar_button_width(const char *aLabel, const char *aHint)
{
    float w1, h1, w2 = 0, h2;
    gUIFont.metrics(aLabel, w1, h1, 13);
    if (aHint)
        gUIFont.metrics(aHint, w2, h2, 10.5f);
    float w = (w1 > w2 ? w1 : w2) + 20;
    return w < 50 ? 50 : (float)floor(w + 0.5f);
}

static void draw_screen()
{
    int i;
    int tick = SDL_GetTicks();     
    static int slidervalue = 0;
    float worldmousex = ((gUIState.mousex - gConfig.mToolkitWidth) / gZoomFactor) - gWorldOfsX;
    float worldmousey = ((gUIState.mousey - 40) / gZoomFactor) - gWorldOfsY;
    float worldmousedownx = ((gUIState.mousedownx - gConfig.mToolkitWidth) / gZoomFactor) - gWorldOfsX;
    float worldmousedowny = ((gUIState.mousedowny - 40) / gZoomFactor) - gWorldOfsY;
    static float physicstick = 0;
    static int lasttick = 0;
    int mousemode = 0;
    static int lastmousemode = 0;



    if (!gUIState.mousedown)
        gMoveUndoSaved = 0;
    gSnapGuideCount = 0;

    ////////////////////////////////////
    // Physics
    ////////////////////////////////////

    if (tick - lasttick > 500)
    {
        // time warp..
        lasttick = tick;
    }

    if (tick - lasttick < 10)
    {
        SDL_Delay(5);
        return;
    }

	// avoid physics getting stuck
	if (physicstick > 10000.0)
	{
		physicstick = 0;
	}

    static int physics_iterations = 0;
    int physms = SDL_GetTicks();

	do_build_nets();

	int chips = (signed)gChip.size();
	int nets = (signed)gNet.size();

    while (lasttick < tick)
    {
		int k;
		for (k = 0; k < gConfig.mPhysicsKHz; k++)
		{

			gAudioOut = gAudioBuffer + gRecordHead;
			gRecordHead++;
			gRecordHead &= AUDIOBUF_SIZE-1;

//#pragma omp parallel default(shared) num_threads(4)

			// Chip updates could be split into jobs for a thread pool.
//#pragma omp for 
			for (i = 0; i < chips; i++)
			{
				if (gChip[i]->mDirty)
				{
					gChip[i]->mDirty = 0;
					gChip[i]->update(physicstick);
				}
			}
		
			// Net updates are relatively simple, and there's relatively few nets..
//#pragma omp for 
			for (i = 0; i < nets; i++)
			{
				if (gNet[i]->mDirty)
				{
					gNet[i]->mDirty = 0;
					gNet[i]->update();
				}
				else
				{
					gNet[i]->mHighFreqChanges = 0;
				}
			}
			physics_iterations++;
        
			physicstick += 1.0 / gConfig.mPhysicsKHz;
		}
       
        lasttick += 1;

        // don't allow for physics to drop framerate too low
        
        if ((signed)SDL_GetTicks() - tick > gConfig.mMaxPhysicsMs)
        {
            lasttick = tick;
        }        
    }

    physms = SDL_GetTicks() - physms;

    ////////////////////////////////////
    // Rendering
    ////////////////////////////////////

    if (gBlackBackground)
		glClearColor(0.071f,0.078f,0.090f,1.0f);
	else
		glClearColor(0.925f,0.933f,0.945f,1.0f);
    glClear( GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT );

    const int TW = gConfig.mToolkitWidth;
    const int ROW = SIDEBAR_ROW_H;

    // Panels
	drawrect(0, 40, TW, gScreenHeight - 40, UI_PANEL);
	drawrect(0, 0, gScreenWidth, 40, UI_TOOLBAR);

    imgui_prepare();

    int listw = TW - SIDEBAR_SCROLL_W - 1;
    int listcount = (signed)gAvailableChip[gVisibleChiplist].size();
    int listmax = listcount * ROW + 8 - (gScreenHeight - 41);

    int loc = -1;
    if (gUIState.scroll && gUIState.mousex < TW && gUIState.mousey > 40)
    {
        slidervalue -= gUIState.scroll * ROW * 3;
    }
    if (slidervalue > listmax) slidervalue = listmax;
    if (slidervalue < 0) slidervalue = 0;

    if (gUIState.mousex < listw && gUIState.mousey > 40)
    {
        loc = (gUIState.mousey - 44 + slidervalue) / ROW;
        if (gUIState.mousey - 44 + slidervalue < 0 || loc >= listcount || !gAvailableChip[gVisibleChiplist][loc])
            loc = -1;
    }

    glEnable(GL_SCISSOR_TEST);
    setscissor(0, 0, listw, gScreenHeight - 41);

    float rowtextofs = (ROW - gUIFont.lineheight(13)) / 2;
    for (i = 0; i < listcount; i++)
    {
        float rowy = 44 + i * ROW - slidervalue;
        if (rowy + ROW < 40 || rowy > gScreenHeight)
            continue;
        if (gAvailableChip[gVisibleChiplist][i])
        {
            if (loc == i)
            {
                gUIState.hotitem = NEWCHIP_ID(loc);
                if(gDragMode == DRAGMODE_NEWCHIP && gUIState.activeitem == 0 && gUIState.mousedown)
                {
                    do_cancel();
                }
                else
                if (gDragMode == DRAGMODE_NONE && gUIState.activeitem == 0 && gUIState.mousedown)
                {
                    // clear multiselect if any
                    gMultiSelectChip.clear();
                    gMultiSelectWire.clear();
                    gMultiselectDirty = 1;
                    int j;
                    for (j = 0; gNewChip == NULL && j < (signed)gChipFactory.size(); j++)
                        gNewChip = gChipFactory[j]->build(gAvailableChip[gVisibleChiplist][i]);
                    if (gNewChip)
                    {
                        gNewChipName = gAvailableChip[gVisibleChiplist][i];
                        gDragMode = DRAGMODE_NEWCHIP;
	                    gUIState.mousedownkeymod &= ~gCloneKeyMask; // stop cloning (if pressed)
                    }
                    gUIState.activeitem = gUIState.hotitem;
                }
                if (gUIState.hotitem == gUIState.activeitem)
                    drawroundrect(4, rowy, listw - 8, ROW, 5, 0xff24426b);
                else
                    drawroundrect(4, rowy, listw - 8, ROW, 5, UI_WIDGET_HOT);
                drawroundrect(4, rowy + 6, 3, ROW - 12, 1.5f, UI_ACCENT);
            }
            if (!(gVisibleChiplist == 3 && i == 8))
                gUIFont.draw(gAvailableChip[gVisibleChiplist][i], 14, rowy + rowtextofs, loc == i ? 0xffffffff : 0xffc9d1d9, 13);
        }
        else
        {
            // group separator
            drawrect(14, rowy + ROW / 2, listw - 28, 1, UI_BORDER);
        }
    }
    glDisable(GL_SCISSOR_TEST);

    imgui_slider(GEN_ID, TW - SIDEBAR_SCROLL_W - 1, 41, SIDEBAR_SCROLL_W, gScreenHeight - 41, UI_PANEL, C_WIDGETTHUMB, C_WIDGETHOT, listmax, slidervalue, (gScreenHeight - 40), ROW);

    // Sidebar edge and toolbar bottom edge
    drawrect(TW - 1, 40, 1, gScreenHeight - 40, UI_BORDER);
    drawrect(0, 40, gScreenWidth, 1, UI_BORDER);

    // Chip category tabs (above the sidebar)
    {
        static const char *tabname[5] = { "Base", "Chips", "In", "Out", "Misc" };
        float tabw = (TW - 8) / 5.0f;
        int t;
        for (t = 0; t < 5; t++)
        {
            if (imgui_toolbutton(GEN_ID * 8 + t, tabname[t], NULL, 4 + t * tabw, 0, tabw, 40, gVisibleChiplist == t, 12))
            {
                int active = gUIState.kbditem;
                do_cancel();
                gUIState.kbditem = active;
                gVisibleChiplist = t;
                slidervalue = 0;
            }
        }
    }

    float xofs = TW + 6;
#define TOOLBTN(label, hint, toggled) \
    (tbw = toolbar_button_width(label, hint), tbx = xofs, xofs += tbw, \
     imgui_toolbutton(GEN_ID, label, hint, tbx, 0, tbw, 40, toggled, 13))
#define TOOLSEP() { xofs += 6; drawrect(xofs, 10, 1, 20, UI_BORDER); xofs += 7; }
    float tbw, tbx;

    if (TOOLBTN("New", "Ctrl+N", 0)) do_resetdialog();
    if (TOOLBTN("Load", "Ctrl+L", 0)) do_loaddialog();
    if (TOOLBTN("Merge", "Ctrl+M", 0)) do_loaddialog(1);
    if (TOOLBTN("Box", "Ctrl+B", 0)) do_loaddialog(2);
    if (TOOLBTN("Save", "Ctrl+S", 0)) do_savedialog();
    TOOLSEP();
    if (TOOLBTN("Undo", "Ctrl+Z", 0))
    {
        int active = gUIState.kbditem;
        do_undo();
        gUIState.kbditem = active;
    }
    if (TOOLBTN("Redo", "Ctrl+Y", 0))
    {
        int active = gUIState.kbditem;
        do_redo();
        gUIState.kbditem = active;
    }
    TOOLSEP();
    if (TOOLBTN("Home", "Ctrl+H", 0)) do_home();
    if (TOOLBTN("Fit", "Ctrl+E", 0)) do_zoomext();
    if (TOOLBTN("Tidy", "Ctrl+T", 0)) do_tidy();
    if (TOOLBTN("Snap", "Ctrl+P", gSnap))
    {
        gSnap = !gSnap;
    }
    if (TOOLBTN("Live", "Ctrl+W", gLiveWires))
    {
        gLiveWires = !gLiveWires;
		gBlackBackground ^= gLiveWires;
    }
    if (TOOLBTN("PNG", "Ctrl+G", 0))
    {
        gSavePNG = 1;
    }
#undef TOOLBTN
#undef TOOLSEP

    {
        float qw = 56;
        if (gScreenWidth - qw - 4 > xofs)
        {
            if (imgui_toolbutton(GEN_ID, "Quit", NULL, gScreenWidth - qw - 4, 0, qw, 40, 0, 13))
            {
                if (okcancel("Are you sure you want to exit?\nAny unsaved changes will be lost."))
                {
                    exit(0);
                }
            }
        }
    }

    if (gUIState.mousex > gConfig.mToolkitWidth && gUIState.mousey > 40)
    {
        if (gDragMode == DRAGMODE_NONE)
        {
            // Check for collisions with wires
            for (i = 0; i < (signed)gWire.size(); i++)
            {
				if (gWire[i]->mBox != 0)
					continue;
                Pin * a, * b;
                a = gWire[i]->mFirst;
                b = gWire[i]->mSecond;
                if (line_point_distance(worldmousex,
                                        worldmousey,
                                        a->mHost->mRotatedX + a->mRotatedX + 0.25,
                                        a->mHost->mRotatedY + a->mRotatedY + 0.25,
                                        b->mHost->mRotatedX + b->mRotatedX + 0.25,
                                        b->mHost->mRotatedY + b->mRotatedY + 0.25) < wire_pick_tolerance())
                {
                    gUIState.hotitem = WIRE_ID(i);
                    int newly_multiselected = 0;
                    if (gUIState.keymod & gSelectKeyMask && gUIState.mousedown && gWire[i]->mMultiSelectState == 0)
                    {
                        newly_multiselected = 1;
                        multiselect_active();
                        gMultiSelectWire.push_back(gWire[i]);
                        gWire[i]->mMultiSelectState = 1;
                        gMultiselectDirty = 1;
                    } 

                    if (gUIState.activeitem == 0 && gUIState.mousedown)
                    {
                        gUIState.activeitem = gUIState.hotitem;
                        if (gUIState.activeitem == WIRE_ID(i))
                            gUIState.kbditem = gUIState.activeitem;
                        if (gWire[i]->mMultiSelectState == 0 && !(gUIState.keymod & gSelectKeyMask))
                        {
                            gMultiselectDirty = 1;
                            gMultiSelectWire.clear();
                            gMultiSelectChip.clear();
                        }
                    }                    
                }
            }
        }

        if (!IS_WIRE_ID(gUIState.hotitem) || gDragMode != DRAGMODE_NONE)
        {
            // Check collisions with chips
            for (i = 0; i < (signed)gChip.size(); i++)
            {
                if (gChip[i]->mBox == 0 &&
					worldmousex > gChip[i]->mRotatedX &&
                    worldmousey > gChip[i]->mRotatedY &&
                    worldmousex < gChip[i]->mRotatedX + gChip[i]->mRotatedW &&
                    worldmousey < gChip[i]->mRotatedY + gChip[i]->mRotatedH)
                {
                    gUIState.hotitem = CHIP_ID(0, i);

                    int j;
                    for (j = 0; j < (signed)gChip[i]->mPin.size(); j++)
                    {
                        if (worldmousex > gChip[i]->mRotatedX + gChip[i]->mPin[j]->mRotatedX &&
                            worldmousey > gChip[i]->mRotatedY + gChip[i]->mPin[j]->mRotatedY &&
                            worldmousex < gChip[i]->mRotatedX + gChip[i]->mPin[j]->mRotatedX + 0.5 &&
                            worldmousey < gChip[i]->mRotatedY + gChip[i]->mPin[j]->mRotatedY + 0.5)
                        {
                            gUIState.hotitem = CHIP_ID(j + 1, i);
                        }
                    }
                    if (gUIState.keymod & gSelectKeyMask && gUIState.mousedown && gChip[i]->mMultiSelectState == 0)
                    {
                        multiselect_active();
                        if (gChip[i]->mMultiSelectState == 0)
                        {
                            gMultiSelectChip.push_back(gChip[i]);
                            gChip[i]->mMultiSelectState = 1;
                        }
                        gMultiselectDirty = 1;
                    }                    

                    if (gUIState.activeitem == 0 && gUIState.mousedown)
                    {
                        gUIState.activeitem = gUIState.hotitem;
                        if (gUIState.activeitem == CHIP_ID(0,i))
                        {
                            gUIState.kbditem = gUIState.activeitem;
                        }
                        if (gChip[i]->mMultiSelectState == 0 && !(gUIState.keymod & gSelectKeyMask))
                        {
                            gMultiselectDirty = 1;
                            gMultiSelectWire.clear();
                            gMultiSelectChip.clear();
                        }
                    }
                    
                }
            }
        }

        if (IS_CHIP_ID(gUIState.activeitem))
        {
            if (GET_PIN_ID(gUIState.activeitem) > 0)
            {
                Pin *hotpin = gChip[GET_CHIP_ID(gUIState.activeitem)]->mPin[GET_PIN_ID(gUIState.activeitem)-1];

                if (gDragMode == DRAGMODE_WIRE)
                {
                    // Accept clicking on a pad to make connection
                    if (gUIState.activeitem == gUIState.hotitem && !gUIState.mousedown)
                    {
                        if (gWireStartDrag != hotpin)
                        {
                            save_undo();
                            add_wire(gWireStartDrag, hotpin);
                            gDragMode = DRAGMODE_NONE;
                        }
                    }
                    // Accept drag-end to make connection
                    if (gUIState.activeitem != gUIState.hotitem && !gUIState.mousedown && IS_CHIP_ID(gUIState.hotitem) && GET_PIN_ID(gUIState.hotitem) > 0)
                    {
                        hotpin = gChip[GET_CHIP_ID(gUIState.hotitem)]->mPin[GET_PIN_ID(gUIState.hotitem)-1];
                        if (gWireStartDrag != hotpin)
                        {
                            save_undo();
                            add_wire(gWireStartDrag, hotpin);
                            gDragMode = DRAGMODE_NONE;
                        }
                    }
                }
                else
                if (gDragMode == DRAGMODE_NONE)
                {
                    gDragMode = DRAGMODE_WIRE;
                    gWireStartDrag = hotpin;
                }
            }
            else
            {
                i = GET_CHIP_ID(gUIState.activeitem);
                // Don't actually move a chip if ctrl is pressed
                if (!(gUIState.mousedownkeymod & gCloneKeyMask))
                {
                    // handle dragging
                    float movex = worldmousex - worldmousedownx;
                    float movey = worldmousey - worldmousedowny;

                    gSnapGuideCount = 0;
                    if (gSnap)
                    {
                        snap_move(gChip[i], movex, movey);
                    }
                    if ((movex != 0 || movey != 0) && !gMoveUndoSaved)
                    {
                        save_undo();
                        gMoveUndoSaved = 1;
                    }
                    if (!gMultiSelectChip.empty())
                    {
                        // multi-select move
                        int c;
                        for (c = 0; c < (signed)gMultiSelectChip.size(); c++)
                        {
                            gMultiSelectChip[c]->mX += movex;
                            gMultiSelectChip[c]->mY += movey;
                            gMultiSelectChip[c]->rotate(gMultiSelectChip[c]->mAngleIn90DegreeSteps);
                        }
                    }
                    else
                    {
                        // not multi-select
                        gChip[i]->mX += movex;
                        gChip[i]->mY += movey;
                        gChip[i]->rotate(gChip[i]->mAngleIn90DegreeSteps);
                    }
                    gUIState.mousedownx += movex * gZoomFactor;
                    gUIState.mousedowny += movey * gZoomFactor;
                }
            }
        }   

        // If nothing is active so far, we're in "move the world" mode
        if (gDragMode == DRAGMODE_NONE && gUIState.activeitem == -1 && gUIState.mousedown)
        {
            // Shift or Ctrl + drag on empty canvas: area select.
            // (Ctrl-dragging from a chip still clones it; that's handled above.)
            if (gUIState.keymod & (gSelectKeyMask | gCloneKeyMask))
            {
                // Move to select-drag mode
                gDragMode = DRAGMODE_SELECT;
            }
            else
            {
                int dx = (int)floor(gUIState.mousedownx - gUIState.mousex);
                int dy = (int)floor(gUIState.mousedowny - gUIState.mousey);
                gWorldOfsX -= dx / gZoomFactor;
                gWorldOfsY -= dy / gZoomFactor;
                gUIState.mousedownx -= dx;
                gUIState.mousedowny -= dy;
                gUIState.kbditem = 0; 
                mousemode = 1;
                if (!(gUIState.keymod & gSelectKeyMask) && (!gMultiSelectWire.empty() || !gMultiSelectChip.empty()))
                {
                    gMultiselectDirty = 1;
                    gMultiSelectWire.clear();
                    gMultiSelectChip.clear();
                }
            }
        }

        // Wire routing: while drawing a wire, clicking empty canvas drops a bend
        // point and continues from there; clicking an existing wire joins it.
        if (gDragMode == DRAGMODE_WIRE && gWireStartDrag &&
            gUIState.mousedown && gUIState.activeitem == 0 && gUIState.hotitem == 0)
        {
            save_undo();
            int target = wire_at(worldmousex, worldmousey);
            if (target >= 0)
            {
                float jx, jy;
                wire_closest_point(target, worldmousex, worldmousey, jx, jy);
                Pin *junction = insert_wire_junction(target, jx, jy);
                add_wire(gWireStartDrag, junction);
                gDragMode = DRAGMODE_NONE;
                gWireStartDrag = NULL;
            }
            else
            {
                float bx, by;
                wire_bend_target(worldmousex, worldmousey, bx, by);
                Pin *bend = create_connection_pin(bx, by);
                add_wire(gWireStartDrag, bend);
                gWireStartDrag = bend;
            }
            gMoveUndoSaved = 1;
            gUIState.activeitem = -1; // consume the click
        }

        if (gDragMode == DRAGMODE_SELECT && !gUIState.mousedown)
        {
            gDragMode = DRAGMODE_NONE;
            gMultiselectDirty = 1;
            for (i = 0; i < (signed)gChip.size(); i++)
            {
				if (gChip[i]->mBox != 0)
					continue;
				
				if (rect_rect_collide(worldmousex, worldmousey, 
									  worldmousedownx, worldmousedowny,
									  gChip[i]->mRotatedX, gChip[i]->mRotatedY, 
									  gChip[i]->mRotatedX + gChip[i]->mRotatedW, gChip[i]->mRotatedY + gChip[i]->mRotatedH))
				{
					if (gChip[i]->mMultiSelectState == 0)
					{
						gMultiSelectChip.push_back(gChip[i]);
						gChip[i]->mMultiSelectState = 1;                        
					}
				}
				
            }
            for (i = 0; i < (signed)gWire.size(); i++)            
            {
				if (gWire[i]->mBox != 0)
					continue;
                Pin * a, * b;
                a = gWire[i]->mFirst;
                b = gWire[i]->mSecond;
                if (rect_line_collide(worldmousex, worldmousey, 
                                      worldmousedownx, worldmousedowny,
                                      a->mHost->mRotatedX + a->mRotatedX + 0.25, a->mHost->mRotatedY + a->mRotatedY + 0.25,
                                      b->mHost->mRotatedX + b->mRotatedX + 0.25, b->mHost->mRotatedY + b->mRotatedY + 0.25))
                {
                    if (gWire[i]->mMultiSelectState == 0)
                    {
                        gMultiSelectWire.push_back(gWire[i]);
                        gWire[i]->mMultiSelectState = 1;
                    }
                }
            }
        }

        // If wire is being dragged, when far enough, split the wire with pin
        if (gDragMode == DRAGMODE_NONE && IS_WIRE_ID(gUIState.activeitem))
        {
            float dist = sqrt(((float)gUIState.mousex - (float)gUIState.mousedownx) * ((float)gUIState.mousex - (float)gUIState.mousedownx) +
                              ((float)gUIState.mousey - (float)gUIState.mousedowny) * ((float)gUIState.mousey - (float)gUIState.mousedowny));
            if (dist > gConfig.mLineSplitDragDistance) 
            {
                // clear multiselect if any
                gMultiSelectChip.clear();
                gMultiSelectWire.clear();
                gMultiselectDirty = 1;                    
                // First check if distance from the dragged position to one of the original pins was 
                // short enough, and draw a new line from said pin instead of splitting the wire.
                split_wire(1);
            }
        }

        // If a chip is ctrl-dragged, clone the chip
        if (gDragMode == DRAGMODE_NONE && IS_CHIP_ID(gUIState.activeitem) && (gUIState.mousedownkeymod & gCloneKeyMask))
        {
            float dist = sqrt(((float)gUIState.mousex - (float)gUIState.mousedownx) * ((float)gUIState.mousex - (float)gUIState.mousedownx) +
                              ((float)gUIState.mousey - (float)gUIState.mousedowny) * ((float)gUIState.mousey - (float)gUIState.mousedowny));
            if (dist > gConfig.mChipCloneDragDistance) 
            {
				save_undo();
                // clear multiselect if any
                gMultiSelectChip.clear();
                gMultiSelectWire.clear();
                gMultiselectDirty = 1;                    
                int oldchipid = GET_CHIP_ID(gUIState.activeitem);
                gMoveUndoSaved = 1;
                gNewChip = NULL;
                for (i = 0; gNewChip == NULL && i < (signed)gChipFactory.size(); i++)
				{
                    gNewChip = gChipFactory[i]->build(gChipName[oldchipid]);
				}

                if (gNewChip)
                {
                    gNewChipName = gChipName[oldchipid];

                    gChip.push_back(gNewChip);
                    gChipName.push_back(gNewChipName);
                    gNewChip->mX = worldmousex - gNewChip->mW / 2;
                    gNewChip->mY = worldmousey - gNewChip->mH / 2;
					
                    gNewChip->rotate(gChip[oldchipid]->mAngleIn90DegreeSteps);
                    gUIState.mousedownx = gUIState.mousex;
                    gUIState.mousedowny = gUIState.mousey;
                    gUIState.mousedownkeymod &= ~gCloneKeyMask; // stop cloning
                    gChip[oldchipid]->clone(gNewChip);
				
					int i;
					for (i = 0; i < (signed)gChip.size(); i++)
					{
						if (gChip[i] == gNewChip)
						{
							gUIState.activeitem = CHIP_ID(0, i);
						}
					}
                    gUIState.hotitem = gUIState.activeitem;
                    gUIState.kbditem = gUIState.activeitem;
                    gNewChip = NULL;
                    gNewChipName = NULL;
				}               
            }
        }

        if ((gUIState.activeitem == 0 && gUIState.scroll) || 
			gUIState.keyentered == SDLK_KP_PLUS || 
			gUIState.keyentered == SDLK_KP_MINUS ||
			gUIState.keyentered == SDLK_PAGEUP ||
			gUIState.keyentered == SDLK_PAGEDOWN)
        {
            float oldfactor = gZoomFactor;
            if (gUIState.scroll > 0 || 
				gUIState.keyentered == SDLK_KP_PLUS ||
				gUIState.keyentered == SDLK_PAGEUP)
            {
                if (gZoomFactor < 30000)
                    gZoomFactor *= 1.2;
            }
            else
            {
                if (gZoomFactor > 1)
                    gZoomFactor /= 1.2;
            }

            gWorldOfsX += (gUIState.mousex - gConfig.mToolkitWidth) / gZoomFactor - (gUIState.mousex - gConfig.mToolkitWidth) / oldfactor;
            gWorldOfsY += (gUIState.mousey - 40) / gZoomFactor - (gUIState.mousey - 40) / oldfactor;
        }
    }

    // Handle keyboard events for selected objects
    if ((!gMultiSelectChip.empty()) || (!gMultiSelectWire.empty()))
    {    
        // multiselect mode
        if (gUIState.keyentered == SDLK_LEFT ||
            gUIState.keyentered == SDLK_RIGHT ||
            gUIState.keyentered == SDLK_UP ||
            gUIState.keyentered == SDLK_DOWN)
        {
            if (!gMultiSelectChip.empty())
                save_undo_for_keyboard_move();
            for (i = 0; i < (signed)gMultiSelectChip.size(); i++)
                move_chip(gMultiSelectChip[i], gUIState.keyentered);
        }

        if (gUIState.keyentered == SDLK_DELETE)
        {
            save_undo();
            // Tricky delete operation.
            // Since wirefry is a recursive operation and deletes chips as well
            // (connection pins), we have no idea where the index goes after
            // deletion. Thus:
            // - go through the whole list of chips
            // - delete the first object which has multi-select on
            // - if no such is found, we're done, otherwise start over
            int found = 1;
            while (found)
            {
                found = 0;
                i = 0;
                while (i < (signed)gChip.size() && gChip[i]->mMultiSelectState == 0) i++;
                if (i < (signed)gChip.size())
                {
                    found = 1;
                    delete_chip(gChip[i]);
                }
            }
            
            // Deletion of wires is easier (although it's unlikely that any remain 
            // at this point due to wirefry..)

            // This operation would be more efficient if done from end to the beginning.
            // Simpler code leads to fewer bugs though, so optimize only if needed.
            for (i = 0; i < (signed)gWire.size(); i++)
            {
                if (gWire[i]->mMultiSelectState)
                {
                    delete gWire[i];
                    gWire.erase(gWire.begin() + i);
                    i--; // go back in indices since the indices have moved.
                }
            }
            // Clean up after work
            gMultiSelectChip.clear();
            gMultiSelectWire.clear();
            gUIState.kbditem = 0;
            gUIState.activeitem = 0;
            gUIState.hotitem = 0;
            build_nets(); // wire removed, rebuild the nets
        }
    }
    else
    {
        // not multi-select..

        if (IS_CHIP_ID(gUIState.kbditem) && GET_PIN_ID(gUIState.kbditem) == 0)
        {
            Chip *c = gChip[GET_CHIP_ID(gUIState.kbditem)];
		    switch (gUIState.keyentered)
            {
            case SDLK_LEFT:
            case SDLK_RIGHT:
            case SDLK_UP:
            case SDLK_DOWN:
                save_undo_for_keyboard_move();
                move_chip(c, gUIState.keyentered);
                break;
            case SDLK_DELETE:
                save_undo();
                delete_chip(c);
				build_nets();
                gUIState.kbditem = 0;
                gUIState.activeitem = 0;
                gUIState.hotitem = 0;
                break;
            }
        }

        if (IS_WIRE_ID(gUIState.kbditem))
        {
		    switch (gUIState.keyentered)
            {
            case SDLK_DELETE:
                save_undo();
                delete gWire[GET_WIRE_ID(gUIState.kbditem)];
                gWire.erase(gWire.begin() + GET_WIRE_ID(gUIState.kbditem));
                gUIState.kbditem = 0;
                gUIState.activeitem = 0;
                gUIState.hotitem = 0;
                build_nets(); // wire removed, rebuild the nets
                break;
            }
        }
    }

    if (gMultiselectDirty)
    {
        // Reset and set chips' and wires' multiselect states
        for (i = 0; i < (signed)gChip.size(); i++)
            gChip[i]->mMultiSelectState = 0;
        for (i = 0; i < (signed)gWire.size(); i++)
            gWire[i]->mMultiSelectState = 0;
        for (i = 0; i < (signed)gMultiSelectChip.size(); i++)
            gMultiSelectChip[i]->mMultiSelectState = 1;
        for (i = 0; i < (signed)gMultiSelectWire.size(); i++)
            gMultiSelectWire[i]->mMultiSelectState = 1;
        gMultiselectDirty = 0;
    }

	do_build_nets();

    glEnable(GL_SCISSOR_TEST);
    setscissor(gConfig.mToolkitWidth,0,gScreenWidth-gConfig.mToolkitWidth,gScreenHeight-41);

    glPushMatrix();
    glTranslatef(gConfig.mToolkitWidth, 40, 0);
    glScalef(gZoomFactor, gZoomFactor, 1);
    glTranslatef(gWorldOfsX, gWorldOfsY, 0);

    // Draw grid: covers the whole view. Minor lines at the snap pitch fade in
    // as you zoom in, major lines every 5 units.
    {
        float wx0 = -gWorldOfsX;
        float wy0 = -gWorldOfsY;
        float wx1 = wx0 + (gScreenWidth - gConfig.mToolkitWidth) / gZoomFactor;
        float wy1 = wy0 + (gScreenHeight - 40) / gZoomFactor;
        float c = gBlackBackground ? 1.0f : 0.0f;
        int level;
        for (level = 0; level < 2; level++)
        {
            float pitch = level ? 5.0f : 0.5f;
            float px = pitch * gZoomFactor;
            float alpha;
            if (level == 0)
            {
                if (px < 7) continue;
                alpha = (px - 7) / 20.0f;
                if (alpha > 1) alpha = 1;
                alpha *= gBlackBackground ? 0.045f : 0.06f;
            }
            else
            {
                if (px < 6) continue;
                alpha = gBlackBackground ? 0.085f : 0.11f;
            }
            float gx0 = (float)floor(wx0 / pitch) * pitch;
            float gy0 = (float)floor(wy0 / pitch) * pitch;
            if ((wx1 - gx0) / pitch + (wy1 - gy0) / pitch > 4000)
                continue;
            if (gConfig.mUseBlending)
            {
                glColor4f(c, c, c, alpha);
            }
            else
            {
                float bg = gBlackBackground ? 0.075f : 0.93f;
                float m = bg + (c - bg) * alpha;
                glColor4f(m, m, m, 1);
            }
            glBegin(GL_LINES);
            float g;
            for (g = gx0; g <= wx1; g += pitch)
            {
                glVertex2f(g, wy0);
                glVertex2f(g, wy1);
            }
            for (g = gy0; g <= wy1; g += pitch)
            {
                glVertex2f(wx0, g);
                glVertex2f(wx1, g);
            }
            glEnd();
        }
    }
    fn.drawstring(TITLE,0.5,0.5,0xff003f00,1);
    fn.drawstring(gConfig.mUserInfo,0.5,1.5,0xff003f00,1);
    fn.drawstring("http://iki.fi/sol/",0.5,2.5,0xff003f00,0.5);

    if (gZoomFactor > 100)
    {
        fn.drawstring("Congrats, you can zoom.",0.57,2.3,0xff003f00,0.05);
        if (gZoomFactor > 1000)
        {
            fn.drawstring("Far enough.",0.63,2.342,0xff003f00,0.005);
            if (gZoomFactor > 10000)
            {
                fn.drawstring("Are we there yet?",0.6515,2.346,0xff003f00,0.0005);
            }
        }
    }
    

    if (gDragMode == DRAGMODE_SELECT)
    {
        float sx = worldmousedownx < worldmousex ? worldmousedownx : worldmousex;
        float sy = worldmousedowny < worldmousey ? worldmousedowny : worldmousey;
        float sw = (float)fabs(worldmousex - worldmousedownx);
        float sh = (float)fabs(worldmousey - worldmousedowny);
        drawrect(sx, sy, sw, sh, 0x263d8bfd);
        drawrectoutline(sx, sy, sw, sh, 1.0f / gZoomFactor, 0xc03d8bfd);
    }

	int color_hotitem1 = 0xffffafaf;
	int color_hotitem2 = 0xffffcfcf;
	int color_hotpin1 = 0x7fffffff;
	int color_hotpin2 = 0x7fffffff;
	int color_pinhilight = 0x9fff0000;
	int color_normalpin = 0x3fffffff;
	int color_hotchip = 0x383d8bfd;
	int color_kbdchip = 0x2a3d8bfd;
	int color_multiselect = 0x223d8bfd;

	if (!gBlackBackground)
	{
		color_hotitem1 = 0xff7f6f6f;
		color_hotitem2 = 0xff7f5f5f;
		color_hotpin1 = 0x7f7f7f7f;
		color_hotpin2 = 0x7f7f7f7f;
		color_pinhilight = 0x9f7f0000;
		color_normalpin = 0x3f7f7f7f;
		color_hotchip = 0x302f6fd6;
		color_kbdchip = 0x262f6fd6;
		color_multiselect = 0x1e2f6fd6;
	}

    for (i = 0; i < (signed)gChip.size(); i++)
    {
		// Don't draw items in boxes
		if (gChip[i]->mBox != 0)
			continue;
        // Render chips rotated with opengl matrices so that all texture stuff etc. works out automatically.
        glPushMatrix();
        glTranslatef(gChip[i]->mX + gChip[i]->mW / 2, gChip[i]->mY + gChip[i]->mH / 2, 0);
        glRotatef(gChip[i]->mAngleIn90DegreeSteps * 90, 0, 0, 1);
        glTranslatef(-(gChip[i]->mX + gChip[i]->mW / 2), -(gChip[i]->mY + gChip[i]->mH / 2), 0);
        {
            Chip *hc = gChip[i];
            int selected = gUIState.kbditem == CHIP_ID(0,i) || hc->mMultiSelectState;
            int hcolor = 0;
            if (gUIState.hotitem == CHIP_ID(0,i))
                hcolor = color_hotchip;
            else if (gUIState.kbditem == CHIP_ID(0,i))
                hcolor = color_kbdchip;
            else if (hc->mMultiSelectState)
                hcolor = color_multiselect;
            if (hcolor)
                drawroundrect(hc->mX-0.3f,hc->mY-0.3f,hc->mW+0.6f,hc->mH+0.6f,0.3f,hcolor);
            if (selected)
                drawrectoutline(hc->mX-0.3f,hc->mY-0.3f,hc->mW+0.6f,hc->mH+0.6f,1.5f / gZoomFactor,0xc03d8bfd);
        }
            
        gChip[i]->render(CHIP_ID(0, i));



        int j;
        for (j = 0; j < (signed)gChip[i]->mPin.size(); j++)
        {
            if (gUIState.hotitem == CHIP_ID(j+1,i))
            {
                drawrect(gChip[i]->mX + gChip[i]->mPin[j]->mX, 
                         gChip[i]->mY + gChip[i]->mPin[j]->mY, 0.5, 0.5, color_hotitem1);
                drawrect(gChip[i]->mX + gChip[i]->mPin[j]->mX + 0.1, 
                         gChip[i]->mY + gChip[i]->mPin[j]->mY + 0.1, 0.3, 0.3, color_hotitem2);
            }
            else
            if (IS_CHIP_ID(gUIState.hotitem) && GET_CHIP_ID(gUIState.hotitem) == i)
            {
                drawrect(gChip[i]->mX + gChip[i]->mPin[j]->mX, 
                         gChip[i]->mY + gChip[i]->mPin[j]->mY, 0.5, 0.5, color_hotpin1);
                drawrect(gChip[i]->mX + gChip[i]->mPin[j]->mX + 0.1, 
                         gChip[i]->mY + gChip[i]->mPin[j]->mY + 0.1, 0.3, 0.3, color_hotpin2);
            }
            else
            {
                if (gUIState.keymod & KMOD_ALT && gChip[i]->mPin[j]->getState() == PINSTATE_READ && gChip[i]->mPin[j]->mNet == NULL)
                {
                    drawrect(gChip[i]->mX + gChip[i]->mPin[j]->mX + 0.1, 
                            gChip[i]->mY + gChip[i]->mPin[j]->mY + 0.1, 0.3, 0.3, color_pinhilight);
                }
                else
                {
                    drawrect(gChip[i]->mX + gChip[i]->mPin[j]->mX + 0.1, 
                            gChip[i]->mY + gChip[i]->mPin[j]->mY + 0.1, 0.3, 0.3, color_normalpin);
                }
            }
        }
        glPopMatrix();
    }

    // Wires are drawn as quads: consistent thickness on every driver and scale.
    float wirehw = 0.04f;
    if (wirehw * gZoomFactor < 0.75f)
        wirehw = 0.75f / gZoomFactor;

    glBegin(GL_QUADS);
    for (i = 0; i < (signed)gWire.size(); i++)
    {
		// Don't draw items in boxes
		if (gWire[i]->mBox != 0)
			continue;

		float rc, bc, gc;
        switch(gWire[i]->mFirst->mNet->mState)
        {
        case NETSTATE_NC:
            rc = 0.48f; gc = 0.51f; bc = 0.55f;
            break;
        case NETSTATE_HIGH:
            rc = 0.25f; gc = 0.87f; bc = 0.42f;
            break;
        case NETSTATE_LOW:
            rc = 0.10f; gc = 0.42f; bc = 0.20f;
            break;
        default:
        //case NETSTATE_INVALID:
            rc = 0.90f; gc = 0.28f; bc = 0.30f;
            break;
        }
      
        if (gUIState.kbditem == WIRE_ID(i))
        {
            rc = (rc + 1) / 2;
            gc = (gc + 1) / 2;
            bc = (bc + 0.5) / 2;
        }
        else        
        if (gWire[i]->mMultiSelectState)
        {
            rc = (rc + 0.75) / 2;
            gc = (gc + 0.75) / 2;
            bc = (bc + 0.25) / 2;
        }

		if (!gBlackBackground)
		{
			rc *= 0.75;
			gc *= 0.75;
			bc *= 0.75;
		}

        if (gLiveWires)
        {
            glColor4f(rc, gc, bc, 1);
        }
        else
        {
			if (gBlackBackground)
				glColor4f(0.75f,0.75f,0.75f,1.0f);
			else
				glColor4f(0,0,0,1.0f);
        }

        Pin * a, * b;
        a = gWire[i]->mFirst;
        b = gWire[i]->mSecond;

        if (IS_WIRE_ID(gUIState.hotitem) &&
            gWire[GET_WIRE_ID(gUIState.hotitem)]->mFirst->mNet ==
            gWire[i]->mFirst->mNet)
        {           
            glColor4f(1,1,0,0.5);
        }

        if (gUIState.hotitem == WIRE_ID(i))
        {
            glColor4f(1,1,1,0.5);
            if (split_wire(0))
            {
                float xv = (a->mHost->mRotatedX + a->mRotatedX + 0.25) - (b->mHost->mRotatedX + b->mRotatedX + 0.25);
                float yv = (a->mHost->mRotatedY + a->mRotatedY + 0.25) - (b->mHost->mRotatedY + b->mRotatedY + 0.25);
                
                float l = sqrt(xv*xv+yv*yv);
                if (l!=0)
                {
                    xv /= l;
                    yv /= l;
                }
                else
                {
                    xv = yv = 0;
                }

                wire_quad(worldmousex-(yv*16)/gZoomFactor,
                          worldmousey+(xv*16)/gZoomFactor,
                          worldmousex+(yv*16)/gZoomFactor,
                          worldmousey-(xv*16)/gZoomFactor, 0.75f / gZoomFactor);

                mousemode = 2;

            }
            glColor4f(1,1,0,1);
        }

        wire_quad(a->mHost->mRotatedX + a->mRotatedX + 0.25f,
                  a->mHost->mRotatedY + a->mRotatedY + 0.25f,
                  b->mHost->mRotatedX + b->mRotatedX + 0.25f,
                  b->mHost->mRotatedY + b->mRotatedY + 0.25f, wirehw);
    }


    if (gDragMode == DRAGMODE_WIRE)
    {
        float tx = worldmousex, ty = worldmousey;
        int hoverpin = IS_CHIP_ID(gUIState.hotitem) && GET_PIN_ID(gUIState.hotitem) > 0;
        if (!hoverpin && gUIState.mousex > gConfig.mToolkitWidth && gUIState.mousey > 40)
        {
            int target = wire_at(worldmousex, worldmousey);
            if (target >= 0)
                wire_closest_point(target, worldmousex, worldmousey, tx, ty);
            else
                wire_bend_target(worldmousex, worldmousey, tx, ty);
            // pin-to-pin alignment guides (shift)
            if (target < 0 && gBendGuideCount)
            {
                int g;
                glColor4f(0.24f,0.55f,0.99f,0.7f);
                for (g = 0; g < gBendGuideCount; g++)
                    wire_quad(gBendGuide[g][0], gBendGuide[g][1], gBendGuide[g][2], gBendGuide[g][3], 0.6f / gZoomFactor);
            }
            // marker for the bend point / junction
            float r = 4.0f / gZoomFactor;
            glColor4f(0.24f,0.55f,0.99f,1);
            wire_quad(tx - r, ty, tx + r, ty, r);
        }
        glColor4f(0.24f,0.55f,0.99f,1);
        wire_quad(tx, ty,
                  gWireStartDrag->mHost->mRotatedX + gWireStartDrag->mRotatedX + 0.25f,
                  gWireStartDrag->mHost->mRotatedY + gWireStartDrag->mRotatedY + 0.25f, wirehw);
    }
    glEnd();

    // Alignment guides from snapping
    if (gSnapGuideCount && IS_CHIP_ID(gUIState.activeitem) && gUIState.mousedown)
    {
        int g;
        glColor4f(0.24f, 0.55f, 0.99f, 0.85f);
        glBegin(GL_QUADS);
        for (g = 0; g < gSnapGuideCount; g++)
            wire_quad(gSnapGuide[g][0], gSnapGuide[g][1], gSnapGuide[g][2], gSnapGuide[g][3], 0.6f / gZoomFactor);
        glEnd();
    }

    if (gDragMode == DRAGMODE_NEWCHIP && gUIState.mousex > gConfig.mToolkitWidth && gUIState.mousey > 40 && gUIState.mousedown)
    {
        save_undo();
        gChip.push_back(gNewChip);
        gChipName.push_back(gNewChipName);
        gDragMode = DRAGMODE_NONE;
        gNewChip->mX = worldmousex - gNewChip->mW / 2;
        gNewChip->mY = worldmousey - gNewChip->mH / 2;
        gNewChip->rotate(gNewChip->mAngleIn90DegreeSteps);
        gMoveUndoSaved = 1;
        gUIState.mousedownx = gUIState.mousex;
        gUIState.mousedowny = gUIState.mousey;
        gUIState.activeitem = CHIP_ID(0, gChip.size() - 1);
        gUIState.kbditem = gUIState.activeitem;
        gNewChip = NULL;
    }

    glPopMatrix();
    glDisable(GL_SCISSOR_TEST);

    // Tooltips
    if (gUIState.activeitem == 0 && gUIState.hotitem != 0 && (tick - gUIState.lasthottick) > gConfig.mTooltipDelay)
    {
        const char *tooltip = NULL;

        if (loc != -1 && !(gVisibleChiplist == 2 && loc == 8))
        {
            if ((loc | (gVisibleChiplist << 16)) != gSidebarTooltipId)
            {
                gSidebarTooltipId = loc | (gVisibleChiplist << 16);
                // Now, *this* is quite wasteful.
                Chip * nChip = NULL;
                int j;
                for (j = 0; nChip == NULL && j < (signed)gChipFactory.size(); j++)
                    nChip = gChipFactory[j]->build(gAvailableChip[gVisibleChiplist][loc]);
                if (nChip)
                {
                    delete[] gSidebarTooltip;
                    if (nChip->mTooltip)
                        gSidebarTooltip = mystrdup(nChip->mTooltip);
                    else
                        gSidebarTooltip = mystrdup(gAvailableChip[gVisibleChiplist][loc]);
                    delete nChip;
                    nChip = NULL;
                    tooltip = gSidebarTooltip;
                }
                else
                {
                    tooltip = NULL;
                }                
            }
            else
            {
                tooltip = gSidebarTooltip;
            }
        }

        if (IS_CHIP_ID(gUIState.hotitem))
        {
            if (GET_PIN_ID(gUIState.hotitem) == 0)
            {
                if (gChip[GET_CHIP_ID(gUIState.hotitem)]->mTooltip == NULL)
                {
                    tooltip = gChipName[GET_CHIP_ID(gUIState.hotitem)];
                }
                else
                {
                    tooltip = gChip[GET_CHIP_ID(gUIState.hotitem)]->mTooltip;
                }
            }
            else
            {
                tooltip = gChip[GET_CHIP_ID(gUIState.hotitem)]->mPin[GET_PIN_ID(gUIState.hotitem)-1]->mTooltip;
            }
        }
        if (IS_WIRE_ID(gUIState.hotitem))
        {
            Wire *w = gWire[GET_WIRE_ID(gUIState.hotitem)];
            switch (w->mFirst->mNet->mState)
            {
            case NETSTATE_NC:
                tooltip = "Not connected:\nNet not connected\nto an input";
                break;
            case NETSTATE_INVALID:
                tooltip = "Invalid state:\nTwo or more outputs\nconnected together\nor invalid wiring\non a chip.";
                break;
            case NETSTATE_HIGH:
                tooltip = "Signal 'High'";
                break;
            case NETSTATE_LOW:
                tooltip = "Signal 'Low'";
                break;
            }
        }
        if (tooltip)
        {
            float w, h;
            gUIFont.metrics(tooltip, w, h, 12.5f);
            float tx = gUIState.mousex + 16.0f, ty = gUIState.mousey + 18.0f;
            // keep inside the window
            if (tx + w + 16 > gScreenWidth) tx = gScreenWidth - w - 16;
            if (ty + h + 12 > gScreenHeight) ty = gUIState.mousey - h - 16.0f;
            if (tx < 2) tx = 2;
            if (ty < 2) ty = 2;
            drawroundrect(tx, ty + 1, w + 16, h + 10, 6, 0x50000000);
            drawroundrect(tx - 1, ty - 1, w + 18, h + 12, 7, 0xff3a414b);
            drawroundrect(tx, ty, w + 16, h + 10, 6, UI_TOOLTIP_BG);
            gUIFont.draw(tooltip, tx + 8, ty + 5, UI_TEXT, 12.5f);
        }
    }

    imgui_finish();

    if (gConfig.mPerformanceIndicators)
    {
        static int frame = 0; frame++;
        #define PERF_FRAMES 50
        static int perf_idx = 0;
        static int perf_data1[PERF_FRAMES];
        static int perf_data2[PERF_FRAMES];
        perf_data1[perf_idx] = tick;
        perf_data2[perf_idx] = physics_iterations;
        char perf_temp[200];
        float fps = 1000.0f / ((float)(perf_data1[perf_idx] - perf_data1[(perf_idx+1) % PERF_FRAMES]) / PERF_FRAMES);
        float mspf = (float)(perf_data1[perf_idx] - perf_data1[(perf_idx+1) % PERF_FRAMES]) / PERF_FRAMES;
        float ppf = (float)(perf_data2[perf_idx] - perf_data2[(perf_idx+1) % PERF_FRAMES]) / PERF_FRAMES;
		sprintf(perf_temp, "%3.0f%%rt, %3.0ffps, %3.0fmspf, %dms phys", ppf*fps / 10.0f / gConfig.mPhysicsKHz, fps, mspf, physms);
        fn.drawstring(perf_temp, gConfig.mToolkitWidth+10, gScreenHeight - 40,0x3fffffff,32);
        sprintf(perf_temp, "font1:%d/%d, font2:%d/%d",fn.mFontCacheTrashed,fn.mFontCacheUse,fn14.mFontCacheTrashed,fn14.mFontCacheUse);
        fn.drawstring(perf_temp, gConfig.mToolkitWidth+10, gScreenHeight - 72,0x3fffffff,32);
		sprintf(perf_temp, "Chips:%d Wires:%d Nets:%d",(int)gChip.size(), (int)gWire.size(), (int)gNet.size());
        fn.drawstring(perf_temp, gConfig.mToolkitWidth+10, gScreenHeight - 104,0x3fffffff,32);
        perf_idx++;
        perf_idx %= PERF_FRAMES;
	}
    fn.fontcacheframe();
    fn14.fontcacheframe();

    if (gDragMode == DRAGMODE_NEWCHIP)
    {
        float w = gNewChip->mW * gZoomFactor;
        float h = gNewChip->mH * gZoomFactor;
        drawroundrect(gUIState.mousex - w/2, gUIState.mousey - h/2, w, h, 4, 0x403d8bfd);
        drawrectoutline(gUIState.mousex - w/2, gUIState.mousey - h/2, w, h, 1.5f, 0xd03d8bfd);
    }

    if (gToastText[0])
    {
        int age = SDL_GetTicks() - gToastTick;
        if (age > 1600)
        {
            gToastText[0] = 0;
        }
        else
        {
            float fade = age > 1200 ? 1.0f - (age - 1200) / 400.0f : 1.0f;
            int a = (int)(fade * 255);
            float w, h;
            gUIFont.metrics(gToastText, w, h, 14);
            float x = gConfig.mToolkitWidth + (gScreenWidth - gConfig.mToolkitWidth - w - 28) / 2;
            float y = gScreenHeight - h - 40;
            drawroundrect(x, y, w + 28, h + 14, 8, ((a * 0xe6 / 255) << 24) | 0x262b32);
            gUIFont.draw(gToastText, x + 14, y + 7, (a << 24) | 0xe6e9ee, 14);
        }
    }

    if (mousemode != lastmousemode || gForceCursorUpdate)
    {
        lastmousemode = mousemode;
        gForceCursorUpdate = 0;
        switch (mousemode)
        {
        case 1:
            SDL_SetCursor(cursor_drag);
            break;
        case 2:
            SDL_SetCursor(cursor_scissors);
            break;
        default:
            SDL_SetCursor(cursor_normal);
        }
    }

    if (gSavePNG)
    {
        gSavePNG = 0;
        do_screengrab();
    }
    SDL_GL_SwapWindow(gWindow);
}

// Scale reported by the OS for the display the window is on, relative to 96 dpi.
// Only used when the window system does not already hand us a high-dpi drawable.
static float display_dpi_scale()
{
    int display = gWindow ? SDL_GetWindowDisplayIndex(gWindow) : 0;
    if (display < 0) display = 0;
    float ddpi = 0, hdpi = 0, vdpi = 0;
    if (SDL_GetDisplayDPI(display, &ddpi, &hdpi, &vdpi) != 0 || hdpi <= 0)
        return 1.0f;
#ifdef OSX_VERSION
    return 1.0f; // macOS reports points vs. pixels through the drawable size instead
#else
    float s = hdpi / 96.0f;
    // round to quarter steps to avoid odd fractional scales
    s = (float)floor(s * 4 + 0.5f) / 4;
    return s < 1.0f ? 1.0f : s;
#endif
}

// Recompute window/pixel/logical sizes and the UI scale. Called on startup, resize
// and when the window moves to a different display.
void update_ui_scale(int aForce)
{
    int ww, wh, pw, ph;
    SDL_GetWindowSize(gWindow, &ww, &wh);
    SDL_GL_GetDrawableSize(gWindow, &pw, &ph);
    if (ww < 1) ww = 1;
    if (wh < 1) wh = 1;
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;

    float windowpixelscale = (float)pw / (float)ww;
    float base = windowpixelscale;
    if (windowpixelscale < 1.01f)
        base = display_dpi_scale(); // window coordinates are pixels; use the display DPI

    if (base > 4.0f) base = 4.0f;
    float multiplier = gConfig.mUIScale;
    if (multiplier <= 0) multiplier = 1.0f;
    if (multiplier < 0.5f) multiplier = 0.5f;
    if (multiplier > 3.0f) multiplier = 3.0f;
    float uiscale = base * multiplier;
    if (uiscale < 0.5f) uiscale = 0.5f;

    int scalechanged = (uiscale != gUIScale) || aForce;

    gWindowPixelScale = windowpixelscale;
    gUIScale = uiscale;
    gPixelWidth = pw;
    gPixelHeight = ph;
    gScreenWidth = (int)floor(pw / gUIScale);
    gScreenHeight = (int)floor(ph / gUIScale);

    glViewport(0, 0, gPixelWidth, gPixelHeight);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluOrtho2D(0, pw / gUIScale, ph / gUIScale, 0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    if (scalechanged)
    {
        gUIFont.invalidate();
        if (gConfig.mCustomCursors)
        {
            // rebuild the bitmap cursor at the new scale
            SDL_Cursor *old = cursor_scissors;
            cursor_scissors = load_cursor("data/cursor_scissors.png", 6, 6);
            if (!cursor_scissors)
                cursor_scissors = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_CROSSHAIR);
            if (old) SDL_FreeCursor(old);
            gForceCursorUpdate = 1;
        }
    }
}

void initvideo()
{
    if (gConfig.mUseBlending)
        glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    update_ui_scale(1);
}

static SDL_Window *create_window(int aMultisample)
{
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, aMultisample ? 1 : 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, aMultisample);

    // Window size is configured in logical units; scale it for the display
    // when the window system works in physical pixels.
    int w = gConfig.mWindowWidth;
    int h = gConfig.mWindowHeight;
    SDL_Rect usable;
    if (gCliW > 0 && gCliH > 0)
    {
        // --size: exact pixels, not clamped to the screen (works with
        // SDL_VIDEODRIVER=offscreen, whose surface size is fixed at creation)
        w = gCliW;
        h = gCliH;
    }
    else if (SDL_GetDisplayUsableBounds(0, &usable) == 0)
    {
        float ddpi, hdpi = 0, vdpi;
        float s = 1.0f;
#ifndef OSX_VERSION
        if (SDL_GetDisplayDPI(0, &ddpi, &hdpi, &vdpi) == 0 && hdpi > 0)
            s = hdpi / 96.0f;
        if (s < 1.0f) s = 1.0f;
#endif
        // With SDL's Windows DPI scaling enabled, bounds are already in points.
        const char *dpiscaling = SDL_GetHint(SDL_HINT_WINDOWS_DPI_SCALING);
        if (dpiscaling && *dpiscaling == '1')
            s = 1.0f;
        w = (int)(w * s);
        h = (int)(h * s);
        if (w > usable.w * 9 / 10) w = usable.w * 9 / 10;
        if (h > usable.h * 9 / 10) h = usable.h * 9 / 10;
    }

    char temp[256];
    sprintf(temp, "%s - %s", TITLE, gConfig.mUserInfo);
    return SDL_CreateWindow(temp,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
}

void audiomixer(void *userdata, Uint8 *stream, int len)
{
    static int filter = 0;
    int n = len / 2;
    short * buf = (short*)stream;
    memset(stream,0,len);
    float step = 1000.0f / gAudioSpec->freq;
    int i;
    for (i = 0; i < n; i++)
    {
        int p = (int)floor(gPlayHead);
        int d = (gAudioBuffer[p] - 127) * 250;
        filter = (d + filter * 15) / 16;
        buf[i] = filter;
        gPlayHead += step;
        if (gPlayHead >= AUDIOBUF_SIZE)
            gPlayHead -= AUDIOBUF_SIZE;
    }
}


static char *cli_abspath(const char *p)
{
#ifdef _WIN32
    char *r = _fullpath(NULL, p, 0);
    return r ? r : mystrdup(p);
#else
    if (p[0] == '/') return mystrdup(p);
    char cwd[4096];
    if (!getcwd(cwd, sizeof(cwd))) return mystrdup(p);
    char *r = new char[strlen(cwd) + strlen(p) + 2];
    sprintf(r, "%s/%s", cwd, p);
    return r;
#endif
}

static void cli_usage()
{
    printf("Atanua Next command line:\n"
           "  atanua [design.atanua]                     open a design in the editor\n"
           "  atanua --render out.png [options] design.atanua\n"
           "        load the design, simulate, save a PNG cropped to the drawing, exit\n"
           "        --toggle abc   switch ON the switches bound to keys a, b, c first\n"
           "        --frames N     frames to simulate before the capture (default 90)\n"
           "        --size WxH     window size in pixels (default: atanua.xml)\n"
           "  atanua --dump-chips chips.json\n"
           "        write every chip type with its size and pad geometry as JSON, exit\n");
    fflush(stdout);
}

static void cli_json_str(FILE *f, const char *s)
{
    fputc('"', f);
    for (; s && *s; s++)
    {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c == '\n') fputs("\\n", f);
        else if (c == '\r') {}
        else if (c == '\t') fputs("\\t", f);
        else if (c < 32) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static void cli_dump_chips(const char *aFname)
{
    static const char *tabname[5] = { "Base", "Chips", "In", "Out", "Misc" };
    FILE *f = fopen(aFname, "w");
    if (!f) { fprintf(stderr, "atanua: cannot write '%s'\n", aFname); return; }
    fprintf(f, "{\n  \"generator\": \"Atanua Next --dump-chips\",\n"
               "  \"units\": \"world units; in .atanua files xpos/ypos = round(x * 65536) with scale=16\",\n"
               "  \"pad_size\": 0.5,\n  \"chips\": [\n");
    int first = 1, k, j, n;
    for (k = 0; k < 6; k++)
    {
        int count = (k < 5) ? (int)gAvailableChip[k].size() : 1;
        for (j = 0; j < count; j++)
        {
            const char *name = (k < 5) ? gAvailableChip[k][j] : "Connection Pin";
            if (!name) continue;
            Chip *c = NULL;
            for (n = 0; c == NULL && n < (signed)gChipFactory.size(); n++)
                c = gChipFactory[n]->build(name);
            if (!c) continue;
            if (!first) fprintf(f, ",\n");
            first = 0;
            fprintf(f, "    {\"name\": "); cli_json_str(f, name);
            fprintf(f, ", \"tab\": "); cli_json_str(f, k < 5 ? tabname[k] : "");
            fprintf(f, ", \"w\": %g, \"h\": %g, \"tooltip\": ", c->mW, c->mH);
            cli_json_str(f, c->mTooltip ? c->mTooltip : "");
            fprintf(f, ",\n     \"pads\": [");
            for (n = 0; n < (signed)c->mPin.size(); n++)
            {
                Pin *p = c->mPin[n];
                fprintf(f, "%s\n       {\"pad\": %d, \"x\": %g, \"y\": %g, \"cx\": %g, \"cy\": %g, \"readonly\": %d, \"tooltip\": ",
                        n ? "," : "", n, p->mX, p->mY, p->mX + 0.25f, p->mY + 0.25f, p->mReadOnly ? 1 : 0);
                cli_json_str(f, p->mTooltip ? p->mTooltip : "");
                fprintf(f, "}");
            }
            fprintf(f, "]}");
        }
    }
    fprintf(f, "\n  ]\n}\n");
    fclose(f);
    printf("atanua: wrote %s\n", aFname);
    fflush(stdout);
}

static void cli_render_step()
{
    gCliFrame++;
    if (gCliFrame == 10)
    {
        do_zoomext();
        // zoom out so labels that extend past their chip outline still fit
        float cx = (gScreenWidth - gConfig.mToolkitWidth) / 2.0f, cy = (gScreenHeight - 40) / 2.0f;
        float old = gZoomFactor;
        gZoomFactor *= 0.8f;
        gWorldOfsX += cx / gZoomFactor - cx / old;
        gWorldOfsY += cy / gZoomFactor - cy / old;
    }
    if (gCliFrame == 11 && gCliToggle)
    {
        const char *t;
        for (t = gCliToggle; *t; t++)
        {
            int i, found = 0;
            char want[32];
            sprintf(want, "switch ('%c')", *t);
            for (i = 0; i < (signed)gChip.size(); i++)
            {
                if (gChip[i]->mBox == 0 && stricmp(gChipName[i], want) == 0)
                {
                    ((SwitchChip*)gChip[i])->setSwitchedOn(1);
                    found = 1;
                }
            }
            if (!found)
                fprintf(stderr, "atanua: --toggle: no switch bound to '%c'\n", *t);
        }
    }
    if (gCliFrame == gCliFrames)
    {
        gSavePNG = 1;
        gCliDone = 1;
    }
}

int main(int argc, char** args)
{
    {
        int i;
        for (i = 1; i < argc; i++)
        {
            if (strcmp(args[i], "--render") == 0 && i + 1 < argc) { gCliRender = 1; gCliPNG = cli_abspath(args[++i]); }
            else if (strcmp(args[i], "--toggle") == 0 && i + 1 < argc) gCliToggle = mystrdup(args[++i]);
            else if (strcmp(args[i], "--frames") == 0 && i + 1 < argc) gCliFrames = atoi(args[++i]);
            else if (strcmp(args[i], "--size") == 0 && i + 1 < argc) sscanf(args[++i], "%dx%d", &gCliW, &gCliH);
            else if (strcmp(args[i], "--dump-chips") == 0 && i + 1 < argc) gCliDump = cli_abspath(args[++i]);
            else if (strcmp(args[i], "--help") == 0 || strcmp(args[i], "-h") == 0) gCliMode = 1;
            else if (args[i][0] != '-') gCliFile = cli_abspath(args[i]);
        }
        if (gCliRender || gCliDump) gCliMode = 1;
        if (gCliFrames < 20) gCliFrames = 20;
#ifdef _WIN32
        if (gCliMode && AttachConsole(ATTACH_PARENT_PROCESS))
        {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
#endif
        if (gCliMode && !gCliRender && !gCliDump) { cli_usage(); return 0; }
        if (gCliRender && !gCliFile) { fprintf(stderr, "atanua: --render needs a design file\n"); cli_usage(); return 1; }
    }

    memset(gAudioBuffer,0,AUDIOBUF_SIZE);

    gotoappdirectory(argc, args);

    gConfig.load();
    // The original default sidebar (115) is too narrow for the category tabs.
    if (gConfig.mToolkitWidth < 160)
        gConfig.mToolkitWidth = 180;

    if (gConfig.mSwapShiftAndCtrl)
    {
        gSelectKeyMask = KMOD_CTRL;
        gCloneKeyMask = KMOD_SHIFT;
    }
    else
    {
        gSelectKeyMask = KMOD_SHIFT;
        gCloneKeyMask = KMOD_CTRL;
    }


    memset(gKeyState,0,sizeof(gKeyState));

    gVisualRand.init_genrand(0xc0cac01a);

    // Let the OS know we render at native resolution (no blurry bitmap stretching),
    // and have SDL report window coordinates in points with a high-dpi drawable.
    // (SDL's experimental SDL_HINT_WINDOWS_DPI_SCALING is deliberately not used: it
    // reports window sizes and mouse coordinates in inconsistent units at fractional
    // scales such as 175%. We work in pixels and derive the scale from the monitor DPI.)
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    SDL_SetHint(SDL_HINT_VIDEO_HIGHDPI_DISABLED, "0");
#ifdef LINUX_VERSION
    // SDL2 prefers X11 (XWayland) even in a Wayland session, which on fractional
    // scales gives a resampled, blurry window and a wrong DPI-guessed UI scale.
    // Native Wayland hands us the real scale; fall back to X11 without a compositor.
    // An SDL_VIDEODRIVER environment variable still takes precedence.
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "wayland,x11");
#endif

    int sdlflags = SDL_INIT_VIDEO;
    
    if (gConfig.mAudioEnable)
        sdlflags |= SDL_INIT_AUDIO;

    if (SDL_Init(sdlflags) < 0) 
    {
        fprintf(stderr, "Video initialization failed: %s\n", SDL_GetError());
        SDL_Quit();
        exit(0);
    }

    if (gConfig.mAudioEnable)
    {
        SDL_AudioSpec *as = new SDL_AudioSpec;
        as->freq = 44100;
        as->format = AUDIO_S16;
        as->channels = 1;
        as->samples = 4096;
        as->callback = audiomixer;
        as->userdata = NULL;
        if (SDL_OpenAudio(as, NULL) < 0)
        {
            fprintf(stderr, "Unable to init SDL audio: %s\n", SDL_GetError());
            exit(1);
        }
        gAudioSpec = as;
        // audio is now started only when the audio device is created, to avoid popping sounds..
        //SDL_PauseAudio(0);
    }

    gWindow = create_window(4);
    if (!gWindow)
        gWindow = create_window(0); // no multisampling available
    if (!gWindow)
    {
        fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
        SDL_Quit();
        exit(0);
    }
    if (!SDL_GL_CreateContext(gWindow))
    {
        fprintf(stderr, "OpenGL context creation failed: %s\n", SDL_GetError());
        SDL_Quit();
        exit(0);
    }
    SDL_GL_SetSwapInterval(1);
    SDL_SetWindowMinimumSize(gWindow, 640, 400);

    gUIFont.load("data/fonts/Inter-Medium.ttf");

    initvideo();

    SDL_StartTextInput();

    fn.load("data/vera31.fnt");
    fn14.load("data/vera14.fnt");

#ifndef __APPLE__ // Use the higher-resolution OSX icon instead
	int x, y, n;
	unsigned char *data = stbi_load("data/icon.png", &x, &y, &n, 4);
    if (data)
	{
		SDL_Surface *icon = SDL_CreateRGBSurfaceFrom(data,x,y,32,x*4,0x000000ff,0x0000ff00, 0x00ff0000, 0xff000000);
		SDL_SetWindowIcon(gWindow, icon);
		SDL_FreeSurface(icon);
		stbi_image_free(data);
	}
#endif

    SDL_ShowCursor(1);

    // Pointer and pan cursors come from the OS so they are crisp at any scale;
    // the scissors (wire cut) cursor is a bitmap scaled to the UI scale.
    cursor_system_arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
    cursor_system_hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZEALL);
    cursor_normal = cursor_system_arrow;
    cursor_drag = cursor_system_hand;
    if (gConfig.mCustomCursors && !cursor_scissors)
        cursor_scissors = load_cursor("data/cursor_scissors.png", 6, 6);
    if (!cursor_scissors)
        cursor_scissors = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_CROSSHAIR);
    SDL_SetCursor(cursor_normal);

    gChipFactory.push_back(new BaseChipFactory);
    gChipFactory.push_back(new PluginChipFactory);


    int i;
    for (i = 0; i < (signed)gChipFactory.size(); i++)
        gChipFactory[i]->getSupportedChips(gAvailableChip);

    if (gCliDump)
    {
        cli_dump_chips(gCliDump);
        SDL_Quit();
        return 0;
    }

    if (gCliW > 0 && gCliH > 0)
    {
        SDL_SetWindowSize(gWindow, gCliW, gCliH);
        // Some video drivers (offscreen, X11/Wayland when the window is larger than the
        // screen) never send a resize event, so pick up the new size right away.
        update_ui_scale(1);
    }

    if (gCliFile)
        do_loaddialog(0, gCliFile);

    while (1)
    {
        process_events();
        if (gCliRender) cli_render_step();
        draw_screen();
        if (gCliDone && !gSavePNG)
        {
            SDL_Quit();
            return 0;
        }
    }

    return 0;
}
