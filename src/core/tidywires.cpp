/*
Atanua Real-Time Logic Simulator - wire tidying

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

// "Tidy wires": deterministic clean-up of foreground wiring.
//
//  1. Drop redundant bends: a free Connection Pin with exactly two wires that
//     lies on the straight line between its two neighbours is removed and the
//     two wires are fused into one.
//  2. Straighten near misses: a wire that is almost horizontal/vertical and
//     has a free Connection Pin at one end gets that pin nudged so the wire
//     becomes exactly axis aligned (without bending any other straight wire).
//  3. Orthogonalize: remaining diagonal wires are replaced by an L (one new
//     Connection Pin) or Z (two new Connection Pins) route. Routes leave chip
//     pins perpendicular to the chip edge they sit on, and must not cross chip
//     bodies, run over pins/wires of other nets, or put a bend on another net.
//     A wire with no acceptable route is left untouched.
//  4. Step 1 again, to clean up bends that became redundant.
//
// Connectivity is never changed: wires are only split (through new pins
// that belong to nothing else) or fused (through pins that belong to nothing
// else), and pins are only moved geometrically.
// Everything iterates in vector index order; std::map/std::set are used for
// lookups only, never iterated, so the result is fully deterministic.

#include "atanua.h"
#include "atanua_internal.h"
#include "tidywires.h"
#include <map>
#include <set>
#include <vector>
#include <algorithm>
#include <math.h>

#ifdef TIDY_SELFTEST
#include <stdio.h>
#endif

#ifdef TIDY_SELFTEST
static int gTidyDbg[8];
#define TDBG(k) gTidyDbg[k]++
#else
#define TDBG(k)
#endif
namespace
{

const float EPS = 0.01f;          // "same coordinate"
const float NEAR_MISS = 0.75f;    // phase 2 threshold
const float CHIP_SHRINK = 0.1f;   // chip body = rotated bounds shrunk by this
const float PIN_CLEAR = 0.3f;     // min distance of a new segment from foreign pins
const float WIRE_CLEAR = 0.25f;   // min distance of a new bend from foreign wires

struct Pt
{
    float x, y;
    Pt() : x(0), y(0) {}
    Pt(float ax, float ay) : x(ax), y(ay) {}
};

struct Tidy
{
    std::set<Chip*> mConn;        // foreground connection pin chips
    std::set<Wire*> mCand;        // wires we may modify
    std::map<Pin*, int> mNet;     // pin -> electrical net id (from wires)
    int mChanges;

    Tidy() : mChanges(0) {}

    static Pt center(Pin *p)
    {
        return Pt(p->mHost->mRotatedX + p->mRotatedX + 0.25f,
                  p->mHost->mRotatedY + p->mRotatedY + 0.25f);
    }

    bool isConn(Pin *p) const { return mConn.count(p->mHost) != 0; }

    int netOf(Pin *p) const
    {
        std::map<Pin*, int>::const_iterator it = mNet.find(p);
        return it == mNet.end() ? -1 : it->second;
    }

    // Two pins share a net (pins without wires share with nobody but themselves).
    bool sameNet(Pin *p, int net) const
    {
        int n = netOf(p);
        return n >= 0 && n == net;
    }

    void wiresOf(Pin *p, std::vector<int> &out) const
    {
        out.clear();
        for (int i = 0; i < (signed)gWire.size(); i++)
            if (gWire[i]->mBox == 0 && (gWire[i]->mFirst == p || gWire[i]->mSecond == p))
                out.push_back(i);
    }

    static Pin *other(Wire *w, Pin *p) { return w->mFirst == p ? w->mSecond : w->mFirst; }

    static bool axisAligned(Pt a, Pt b)
    {
        return fabs(a.x - b.x) <= EPS || fabs(a.y - b.y) <= EPS;
    }

    static float segDist(Pt p, Pt a, Pt b)
    {
        float dx = b.x - a.x, dy = b.y - a.y;
        float l2 = dx * dx + dy * dy;
        float t = 0;
        if (l2 > 0)
        {
            t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
        }
        float qx = a.x + t * dx - p.x, qy = a.y + t * dy - p.y;
        return sqrt(qx * qx + qy * qy);
    }

    // ------------------------------------------------------------------
    // Net computation (union-find over all wires, including boxes).
    Pin *find(std::map<Pin*, Pin*> &par, Pin *p)
    {
        Pin *r = p;
        for (;;)
        {
            std::map<Pin*, Pin*>::iterator it = par.find(r);
            if (it == par.end() || it->second == r) break;
            r = it->second;
        }
        // path compression
        while (p != r)
        {
            Pin *n = par[p];
            par[p] = r;
            p = n;
        }
        return r;
    }

    void computeNets()
    {
        std::map<Pin*, Pin*> par;
        int i;
        for (i = 0; i < (signed)gWire.size(); i++)
        {
            Pin *a = gWire[i]->mFirst, *b = gWire[i]->mSecond;
            if (!par.count(a)) par[a] = a;
            if (!par.count(b)) par[b] = b;
            Pin *ra = find(par, a), *rb = find(par, b);
            if (ra != rb) par[ra] = rb;
        }
        std::map<Pin*, int> rootid;
        int next = 0;
        mNet.clear();
        for (i = 0; i < (signed)gWire.size(); i++)
        {
            Pin *ends[2] = { gWire[i]->mFirst, gWire[i]->mSecond };
            for (int e = 0; e < 2; e++)
            {
                Pin *r = find(par, ends[e]);
                if (!rootid.count(r)) rootid[r] = next++;
                mNet[ends[e]] = rootid[r];
            }
        }
    }

    // ------------------------------------------------------------------
    Pin *newConnPin(Pt c, int net)
    {
        Chip *chip = gChipFactory[0]->build("Connection Pin");
        gChip.push_back(chip);
        gChipName.push_back("Connection Pin");
        chip->mX = c.x - chip->mW / 2;
        chip->mY = c.y - chip->mH / 2;
        chip->rotate(0);
        mConn.insert(chip);
        mNet[chip->mPin[0]] = net;
        return chip->mPin[0];
    }

    void moveConnPin(Pin *p, Pt c)
    {
        Chip *chip = p->mHost;
        chip->mX = c.x - chip->mW / 2;
        chip->mY = c.y - chip->mH / 2;
        chip->rotate(chip->mAngleIn90DegreeSteps);
    }

    void deleteWireAt(int idx)
    {
        mCand.erase(gWire[idx]);
        delete gWire[idx];
        gWire.erase(gWire.begin() + idx);
    }

    void deleteChip(Chip *c)
    {
        for (int i = 0; i < (signed)gChip.size(); i++)
        {
            if (gChip[i] == c)
            {
                gChip.erase(gChip.begin() + i);
                gChipName.erase(gChipName.begin() + i);
                break;
            }
        }
        mConn.erase(c);
        mNet.erase(c->mPin[0]);
        delete c;
    }

    // ------------------------------------------------------------------
    // Phase 1: remove straight pass-through connection pins.
    void removeRedundantBends()
    {
        std::vector<int> ws;
        for (int ci = 0; ci < (signed)gChip.size(); ci++)
        {
            Chip *c = gChip[ci];
            if (c->mBox != 0 || !mConn.count(c))
                continue;
            Pin *cp = c->mPin[0];
            wiresOf(cp, ws);
            if (ws.size() != 2)
                continue;
            Wire *w1 = gWire[ws[0]], *w2 = gWire[ws[1]];
            if (!mCand.count(w1) || !mCand.count(w2))
                continue;
            Pin *a = other(w1, cp), *b = other(w2, cp);
            if (a == cp || b == cp || a == b)
                continue;
            Pt pa = center(a), pb = center(b), pc = center(cp);
            // pc must lie strictly between pa and pb, on the line
            float dot = (pa.x - pc.x) * (pb.x - pc.x) + (pa.y - pc.y) * (pb.y - pc.y);
            if (dot >= 0)
                continue;
            if (segDist(pc, pa, pb) > 0.05f)
                continue;

            // Fuse: w1 now runs a-b, w2 goes away, and so does the pin.
            if (w1->mFirst == cp) w1->mFirst = b; else w1->mSecond = b;
            deleteWireAt(ws[1]); // ws[1] > ws[0], so ws[0] stays valid
            for (int i = 0; i < (signed)gWire.size(); i++)
            {
                if (gWire[i] != w1 &&
                    ((gWire[i]->mFirst == a && gWire[i]->mSecond == b) ||
                     (gWire[i]->mFirst == b && gWire[i]->mSecond == a)))
                {
                    deleteWireAt(ws[0]); // a-b already exists elsewhere
                    break;
                }
            }
            deleteChip(c);
            ci--;
            mChanges++;
        }
    }

    // ------------------------------------------------------------------
    // Is point c a reasonable place to put / move a connection pin of net 'net'?
    bool spotFree(Pt c, int net, Pin *ignore, Pin *ignore2 = NULL)
    {
        for (int i = 0; i < (signed)gChip.size(); i++)
        {
            Chip *ch = gChip[i];
            if (ch->mBox != 0)
                continue;
            if (!mConn.count(ch))
            {
                if (c.x > ch->mRotatedX + CHIP_SHRINK && c.x < ch->mRotatedX + ch->mRotatedW - CHIP_SHRINK &&
                    c.y > ch->mRotatedY + CHIP_SHRINK && c.y < ch->mRotatedY + ch->mRotatedH - CHIP_SHRINK)
                    { TDBG(0); return false; }
            }
            for (int j = 0; j < (signed)ch->mPin.size(); j++)
            {
                Pin *p = ch->mPin[j];
                if (p == ignore || p == ignore2)
                    continue;
                Pt pp = center(p);
                if (fabs(pp.x - c.x) < PIN_CLEAR && fabs(pp.y - c.y) < PIN_CLEAR)
                    { TDBG(1); return false; }
            }
        }
        (void)net;
        return true;
    }

    // Phase 2: nudge free connection pins to make near-miss wires straight.
    bool tryNudge(Wire *w, Pin *p, Pin *q)
    {
        if (!isConn(p))
            return false;
        Pt pp = center(p), pq = center(q);
        float dx = fabs(pp.x - pq.x), dy = fabs(pp.y - pq.y);
        Pt target = pp;
        bool moveY; // true: align y (wire becomes horizontal)
        if (dy <= dx) { moveY = true; target.y = pq.y; }
        else          { moveY = false; target.x = pq.x; }
        if ((moveY ? dy : dx) >= NEAR_MISS)
            return false;

        std::vector<int> ws;
        wiresOf(p, ws);
        for (int i = 0; i < (signed)ws.size(); i++)
        {
            Wire *o = gWire[ws[i]];
            if (!mCand.count(o))
                return false; // would modify a wire we must not touch
            if (o == w)
                continue;
            Pt po = center(other(o, p));
            bool straightBefore = axisAligned(pp, po);
            bool straightAfter = axisAligned(target, po);
            if (straightBefore && !straightAfter)
                return false;
            if (fabs(target.x - po.x) <= EPS && fabs(target.y - po.y) <= EPS)
                return false; // would collapse onto a neighbour
        }
        if (!spotFree(target, netOf(p), p))
            return false;
        moveConnPin(p, target);
        mChanges++;
        return true;
    }

    void straightenNearMisses()
    {
        for (int i = 0; i < (signed)gWire.size(); i++)
        {
            Wire *w = gWire[i];
            if (w->mBox != 0 || !mCand.count(w))
                continue;
            Pt a = center(w->mFirst), b = center(w->mSecond);
            if (axisAligned(a, b))
                continue;
            if (!tryNudge(w, w->mFirst, w->mSecond))
                tryNudge(w, w->mSecond, w->mFirst);
        }
    }

    // ------------------------------------------------------------------
    // Phase 3 helpers.

    // Outward direction of a real chip pin (perpendicular to the edge it sits
    // on). Returns false for connection pins and ambiguous (corner) pins.
    bool outward(Pin *p, int &ox, int &oy)
    {
        ox = oy = 0;
        if (isConn(p))
            return false;
        Chip *c = p->mHost;
        Pt pc = center(p);
        float d[4] = {
            pc.x - c->mRotatedX,                      // left
            c->mRotatedX + c->mRotatedW - pc.x,       // right
            pc.y - c->mRotatedY,                      // top
            c->mRotatedY + c->mRotatedH - pc.y        // bottom
        };
        int best = 0;
        for (int i = 1; i < 4; i++)
            if (d[i] < d[best]) best = i;
        for (int i = 0; i < 4; i++)
            if (i != best && d[i] <= d[best] + EPS)
                return false;
        static const int dx[4] = { -1, 1, 0, 0 };
        static const int dy[4] = { 0, 0, -1, 1 };
        ox = dx[best];
        oy = dy[best];
        return true;
    }

    // Does an axis-aligned segment a-b intrude into the body of a chip?
    // A segment ending at one of the chip's own pins may cross the small strip
    // between the pin and the chip edge.
    bool hitsChips(Pt a, Pt b, Pin *pa, Pin *pb)
    {
        bool horiz = fabs(a.y - b.y) <= EPS;
        for (int i = 0; i < (signed)gChip.size(); i++)
        {
            Chip *c = gChip[i];
            if (c->mBox != 0 || mConn.count(c))
                continue;
            float x0 = c->mRotatedX + CHIP_SHRINK, x1 = c->mRotatedX + c->mRotatedW - CHIP_SHRINK;
            float y0 = c->mRotatedY + CHIP_SHRINK, y1 = c->mRotatedY + c->mRotatedH - CHIP_SHRINK;
            float lo, hi, ca, cb;
            if (horiz)
            {
                if (a.y <= y0 || a.y >= y1) continue;
                ca = a.x; cb = b.x;
                lo = std::max(std::min(a.x, b.x), x0);
                hi = std::min(std::max(a.x, b.x), x1);
            }
            else
            {
                if (a.x <= x0 || a.x >= x1) continue;
                ca = a.y; cb = b.y;
                lo = std::max(std::min(a.y, b.y), y0);
                hi = std::min(std::max(a.y, b.y), y1);
            }
            if (hi <= lo)
                continue;
            // Allowed only if it's the stub next to our own pin.
            bool ok = false;
            if (pa && pa->mHost == c && fabs(lo - ca) <= 0.45f && fabs(hi - ca) <= 0.45f)
                ok = true;
            if (pb && pb->mHost == c && fabs(lo - cb) <= 0.45f && fabs(hi - cb) <= 0.45f)
                ok = true;
            if (!ok)
                return true;
        }
        return false;
    }

    bool routeOk(const std::vector<Pt> &pts, Pin *A, Pin *B, Wire *self, int net)
    {
        int n = (int)pts.size();
        int s;
        for (s = 0; s + 1 < n; s++)
        {
            Pt a = pts[s], b = pts[s + 1];
            if (!axisAligned(a, b))
                { TDBG(2); return false; }
            if (fabs(a.x - b.x) + fabs(a.y - b.y) <= EPS)
                { TDBG(3); return false; }
            if (hitsChips(a, b, s == 0 ? A : NULL, s + 1 == n - 1 ? B : NULL))
                { TDBG(4); return false; }
        }

        // Foreign pins on or next to the new segments.
        for (int i = 0; i < (signed)gChip.size(); i++)
        {
            Chip *c = gChip[i];
            if (c->mBox != 0)
                continue;
            for (int j = 0; j < (signed)c->mPin.size(); j++)
            {
                Pin *p = c->mPin[j];
                if (p == A || p == B || sameNet(p, net))
                    continue;
                Pt pp = center(p);
                for (s = 0; s + 1 < n; s++)
                    if (segDist(pp, pts[s], pts[s + 1]) < PIN_CLEAR)
                        { TDBG(5); return false; }
            }
        }

        // Foreign wires: no collinear overlap, no bend sitting on them.
        for (int i = 0; i < (signed)gWire.size(); i++)
        {
            Wire *w = gWire[i];
            if (w == self || w->mBox != 0 || sameNet(w->mFirst, net))
                continue;
            Pt wa = center(w->mFirst), wb = center(w->mSecond);
            for (int k = 1; k + 1 < n; k++)
                if (segDist(pts[k], wa, wb) < WIRE_CLEAR)
                    { TDBG(6); return false; }
            bool wh = fabs(wa.y - wb.y) <= EPS, wv = fabs(wa.x - wb.x) <= EPS;
            if (!wh && !wv)
                continue;
            for (s = 0; s + 1 < n; s++)
            {
                Pt a = pts[s], b = pts[s + 1];
                bool sh = fabs(a.y - b.y) <= EPS;
                float lo, hi;
                if (sh && wh && fabs(a.y - wa.y) < 0.05f)
                {
                    lo = std::max(std::min(a.x, b.x), std::min(wa.x, wb.x));
                    hi = std::min(std::max(a.x, b.x), std::max(wa.x, wb.x));
                }
                else if (!sh && wv && fabs(a.x - wa.x) < 0.05f)
                {
                    lo = std::max(std::min(a.y, b.y), std::min(wa.y, wb.y));
                    hi = std::min(std::max(a.y, b.y), std::max(wa.y, wb.y));
                }
                else
                    continue;
                if (hi - lo > 0.05f)
                    { TDBG(7); return false; }
            }
        }
        return true;
    }

    struct Route
    {
        std::vector<Pt> pts;
        int score;
        int order;
    };

    static bool routeLess(const Route &a, const Route &b)
    {
        if (a.score != b.score) return a.score > b.score;
        return a.order < b.order;
    }

    static int legScore(Pt from, Pt to, bool has, int ox, int oy)
    {
        if (!has) return 0;
        float dx = to.x - from.x, dy = to.y - from.y;
        int sx = dx > EPS ? 1 : (dx < -EPS ? -1 : 0);
        int sy = dy > EPS ? 1 : (dy < -EPS ? -1 : 0);
        if (sx == ox && sy == oy) return 10;
        if (sx == -ox && sy == -oy) return -100;
        return 0;
    }

    static float snap(float v) { return floor(v * 2 + 0.5f) / 2; }

    bool orthogonalize(Wire *w)
    {
        Pin *A = w->mFirst, *B = w->mSecond;
        Pt a = center(A), b = center(B);
        if (axisAligned(a, b))
            return false;
        int net = netOf(A);
        int aox, aoy, box, boy;
        bool ha = outward(A, aox, aoy), hb = outward(B, box, boy);

        std::vector<Route> routes;
        int order = 0;
        // L shapes
        {
            Route r;
            r.pts.push_back(a); r.pts.push_back(Pt(b.x, a.y)); r.pts.push_back(b);
            routes.push_back(r);
            r.pts[1] = Pt(a.x, b.y);
            routes.push_back(r);
        }
        // Z shapes, vertical run at x = xm (horizontal legs at both ends)
        int k;
        for (int axis = 0; axis < 2; axis++)
        {
            float lo = axis == 0 ? std::min(a.x, b.x) : std::min(a.y, b.y);
            float hi = axis == 0 ? std::max(a.x, b.x) : std::max(a.y, b.y);
            float mid = snap((lo + hi) / 2);
            for (k = 0; k <= 12; k++)
            {
                float m = mid + ((k & 1) ? 1 : -1) * 0.5f * ((k + 1) / 2);
                if (m <= lo + 0.4f || m >= hi - 0.4f)
                    continue;
                Route r;
                r.pts.push_back(a);
                if (axis == 0) { r.pts.push_back(Pt(m, a.y)); r.pts.push_back(Pt(m, b.y)); }
                else           { r.pts.push_back(Pt(a.x, m)); r.pts.push_back(Pt(b.x, m)); }
                r.pts.push_back(b);
                routes.push_back(r);
            }
        }
        for (int i = 0; i < (signed)routes.size(); i++)
        {
            Route &r = routes[i];
            int n = (int)r.pts.size();
            r.order = order++;
            r.score = legScore(r.pts[0], r.pts[1], ha, aox, aoy) +
                      legScore(r.pts[n - 1], r.pts[n - 2], hb, box, boy) -
                      (n - 2); // fewer bends preferred
        }
        std::stable_sort(routes.begin(), routes.end(), routeLess);

        for (int i = 0; i < (signed)routes.size(); i++)
        {
            Route &r = routes[i];
            if (r.score < -50)
                break; // only routes that dive into a chip remain
            if (!routeOk(r.pts, A, B, w, net))
                continue;
            int n = (int)r.pts.size();
            bool free = true;
            for (k = 1; k + 1 < n && free; k++)
                if (!spotFree(r.pts[k], net, A, B))
                    free = false;
            if (!free)
                continue;

            // Build it: w becomes the first leg, the rest are new wires.
            Pin *prev = A;
            Wire *first = w;
            for (k = 1; k < n; k++)
            {
                Pin *next = (k == n - 1) ? B : newConnPin(r.pts[k], net);
                if (k == 1)
                {
                    first->mFirst = prev;
                    first->mSecond = next;
                }
                else
                {
                    Wire *nw = new Wire(prev, next);
                    gWire.push_back(nw);
                    mCand.insert(nw);
                }
                prev = next;
            }
            mChanges++;
            return true;
        }
        return false;
    }

    void orthogonalizeAll()
    {
        std::vector<Wire*> todo;
        for (int i = 0; i < (signed)gWire.size(); i++)
            if (gWire[i]->mBox == 0 && mCand.count(gWire[i]))
                todo.push_back(gWire[i]);
        for (int i = 0; i < (signed)todo.size(); i++)
            orthogonalize(todo[i]);
    }

    // ------------------------------------------------------------------
    int run()
    {
        int i;
        for (i = 0; i < (signed)gChip.size(); i++)
            if (gChip[i]->mBox == 0 && stricmp(gChipName[i], "Connection Pin") == 0)
                mConn.insert(gChip[i]);

        // Selection snapshot; the vectors are cleared because wires/chips may
        // be deleted below (build_nets() would clear them right after anyway).
        bool selectedOnly = false;
        for (i = 0; i < (signed)gMultiSelectWire.size(); i++)
        {
            if (gMultiSelectWire[i]->mBox == 0)
            {
                mCand.insert(gMultiSelectWire[i]);
                selectedOnly = true;
            }
        }
        if (!selectedOnly)
            for (i = 0; i < (signed)gWire.size(); i++)
                if (gWire[i]->mBox == 0)
                    mCand.insert(gWire[i]);
        gMultiSelectWire.clear();
        gMultiSelectChip.clear();

        computeNets();

        removeRedundantBends();
        straightenNearMisses();
        orthogonalizeAll();
        removeRedundantBends();
        return mChanges;
    }
};

#ifdef TIDY_SELFTEST
// Partition of all non-connection-pin pins into nets, as a label per pin.
void selftest_partition(std::vector<Pin*> &pins, std::vector<int> &label)
{
    std::set<Chip*> conn;
    int i, j;
    pins.clear();
    for (i = 0; i < (signed)gChip.size(); i++)
    {
        if (gChip[i]->mBox == 0 && stricmp(gChipName[i], "Connection Pin") == 0)
            continue;
        for (j = 0; j < (signed)gChip[i]->mPin.size(); j++)
            pins.push_back(gChip[i]->mPin[j]);
    }
    Tidy t;
    t.computeNets();
    // label = index of first pin (in 'pins' order) of the same net
    std::map<int, int> first;
    label.resize(pins.size());
    for (i = 0; i < (signed)pins.size(); i++)
    {
        int n = t.netOf(pins[i]);
        if (n < 0) { label[i] = i; continue; }
        if (!first.count(n)) first[n] = i;
        label[i] = first[n];
    }
}

int selftest_diagonals()
{
    int c = 0;
    for (int i = 0; i < (signed)gWire.size(); i++)
        if (gWire[i]->mBox == 0 &&
            !Tidy::axisAligned(Tidy::center(gWire[i]->mFirst), Tidy::center(gWire[i]->mSecond)))
            c++;
    return c;
}
#endif

} // namespace

int do_tidy_wires()
{
#ifdef TIDY_SELFTEST
    std::vector<Pin*> pins0, pins1;
    std::vector<int> lab0, lab1;
    selftest_partition(pins0, lab0);
    int diag0 = selftest_diagonals();
    int wires0 = (int)gWire.size(), chips0 = (int)gChip.size();
    Uint32 t0 = SDL_GetTicks();
#endif

    Tidy t;
    int changes = t.run();

#ifdef TIDY_SELFTEST
    Uint32 t1 = SDL_GetTicks();
    selftest_partition(pins1, lab1);
    int ok = pins0 == pins1 && lab0 == lab1;
    FILE *f = fopen("tidy_selftest.log", "a");
    if (f)
    {
        fprintf(f, "changes=%d time=%ums wires %d->%d chips %d->%d diagonal %d->%d connectivity %s\n",
            changes, (unsigned)(t1 - t0), wires0, (int)gWire.size(), chips0, (int)gChip.size(),
            diag0, selftest_diagonals(), ok ? "PRESERVED" : "BROKEN");
        fprintf(f, "  reject: spotchip=%d spotpin=%d notaxis=%d degen=%d chipbody=%d pin=%d bendonwire=%d overlap=%d\n", gTidyDbg[0], gTidyDbg[1], gTidyDbg[2], gTidyDbg[3], gTidyDbg[4], gTidyDbg[5], gTidyDbg[6], gTidyDbg[7]);
        // Idempotence: a second run on the result should do (almost) nothing.
        Tidy t2;
        int again = t2.run();
        selftest_partition(pins1, lab1);
        fprintf(f, "  second run: changes=%d diagonal=%d connectivity %s\n", again,
            selftest_diagonals(), (pins0 == pins1 && lab0 == lab1) ? "PRESERVED" : "BROKEN");
        changes += again;
        fclose(f);
    }
#endif
    return changes;
}
