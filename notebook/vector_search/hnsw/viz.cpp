/*
    viz.cpp -- draw an HNSW graph as the stacked-layers picture.

    build a small index on 2D mock embeddings (so a point's own coordinates
    are its position in the drawing), then emit an SVG where each layer is an
    isometric plane, nodes sit at their embedding position, and the links
    found on each layer are drawn between them. one node is picked out in blue,
    its links highlighted, to echo "insert this vector and find its neighbors".

    run:  g++ -std=c++17 -O2 viz.cpp -o /tmp/viz && (cd . && /tmp/viz)
    out:  hnsw.svg   (open in any browser)
*/
#include "hnsw.h"
#include <fstream>

using namespace std;

/* ---------------- isometric projection of a stack of planes ---------------- */
struct P2 { double x, y; };

static const double AX = 600, AY = 150;   // plane "width" axis: right and down
static const double BX = 330, BY = -210;  // plane "depth" axis: right and up
static const double GAP = 270;            // vertical rise per layer
static const double MARGIN = 0.16;        // keep nodes off the plane edges

// plane-local (u,v) in [0,1]^2 on layer L -> screen point
static P2 project(double u, double v, int L) {
    return { u * AX + v * BX, u * AY + v * BY - L * GAP };
}

/* ---------------- tiny SVG writer ---------------- */
struct SVG {
    string body;
    double minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9;
    void seen(P2 p) {
        minx = min(minx, p.x); maxx = max(maxx, p.x);
        miny = min(miny, p.y); maxy = max(maxy, p.y);
    }
    void line(P2 a, P2 b, const string& attrs) {
        seen(a); seen(b);
        body += "<line x1='" + to_string(a.x) + "' y1='" + to_string(a.y) +
                "' x2='" + to_string(b.x) + "' y2='" + to_string(b.y) + "' " + attrs + "/>\n";
    }
    void poly(const vector<P2>& pts, const string& attrs) {
        body += "<polygon points='";
        for (auto p : pts) { seen(p); body += to_string(p.x) + "," + to_string(p.y) + " "; }
        body += "' " + attrs + "/>\n";
    }
    void ellipse(P2 c, double rx, double ry, const string& attrs) {
        seen({c.x - rx, c.y - ry}); seen({c.x + rx, c.y + ry});
        body += "<ellipse cx='" + to_string(c.x) + "' cy='" + to_string(c.y) +
                "' rx='" + to_string(rx) + "' ry='" + to_string(ry) + "' " + attrs + "/>\n";
    }
    void text(P2 p, const string& s, const string& attrs) {
        seen(p);
        body += "<text x='" + to_string(p.x) + "' y='" + to_string(p.y) + "' " + attrs + ">" + s + "</text>\n";
    }
    void raw(const string& s) { body += s; }
};

int main() {
    /* ---- 2D mock embeddings: a few blobs at distinct angles from the origin,
            so cosine distance (which only sees direction) tells them apart ---- */
    const int NCL = 4;
    const double angles[NCL] = {55, 145, 235, 325};   // degrees, well spread
    const int per[NCL]       = {4, 3, 4, 3};           // 14 points, so layers stay airy
    const double R = 7.5;
    const double MINDIST = 2.1;                         // keep drawn disks from overlapping
    mt19937 rng(11);
    normal_distribution<double> blob(0.0, 0.95);

    vector<array<double, 2>> pts;
    for (int c = 0; c < NCL; c++) {
        double a = angles[c] * M_PI / 180.0;
        for (int i = 0; i < per[c]; i++) {
            array<double,2> p{};
            for (int tries = 0; tries < 80; tries++) {   // rejection-sample for spacing
                p = {R * cos(a) + blob(rng), R * sin(a) + blob(rng)};
                bool ok = true;
                for (auto& q : pts) {
                    double dx = p[0]-q[0], dy = p[1]-q[1];
                    if (dx*dx + dy*dy < MINDIST*MINDIST) { ok = false; break; }
                }
                if (ok) break;
            }
            pts.push_back(p);
        }
    }
    int N = pts.size();

    /* ---- build the index (M = 3, like the picture: 3 links per node above L0) ---- */
    HNSW index(3, 64, 16);
    for (int i = 0; i < N; i++)
        index.insert(i, {(float)pts[i][0], (float)pts[i][1]});
    auto snap = index.snapshot();

    cout << "nodes " << N << ", layers 0.." << snap.max_level
         << ", entry id " << snap.entry_id << "\n";
    {
        vector<int> cnt(snap.max_level + 1, 0);
        for (auto& n : snap.nodes) for (int l = 0; l <= n.level; l++) cnt[l]++;
        for (int l = 0; l <= snap.max_level; l++) cout << "  L" << l << ": " << cnt[l] << " nodes\n";
    }

    /* ---- normalize embedding coords to plane-local (u,v), shared across layers ---- */
    double mnx = 1e9, mny = 1e9, mxx = -1e9, mxy = -1e9;
    for (auto& p : pts) { mnx=min(mnx,p[0]); mxx=max(mxx,p[0]); mny=min(mny,p[1]); mxy=max(mxy,p[1]); }
    auto uv = [&](int id) -> pair<double,double> {
        double u = MARGIN + (pts[id][0]-mnx)/(mxx-mnx)*(1-2*MARGIN);
        double v = MARGIN + (pts[id][1]-mny)/(mxy-mny)*(1-2*MARGIN);
        return {u, v};
    };

    /* ---- pick a focus node to highlight: the highest-level node that still
            has a layer above it (so we get the "ghost" marker up top, like the
            dashed ellipse in the reference picture). fall back to the entry. ---- */
    int focus = snap.entry_id, focus_lvl = -1;
    for (auto& n : snap.nodes)
        if (n.level > focus_lvl && n.level < snap.max_level) { focus = n.id; focus_lvl = n.level; }
    if (focus_lvl < 0) { focus = snap.entry_id; for (auto& n : snap.nodes) if (n.id==focus) focus_lvl=n.level; }

    // level of every node, and the set of focus's neighbors at layer 0 (its new links)
    vector<int> level(N, 0);
    for (auto& n : snap.nodes) level[n.id] = n.level;
    // the focus node's own chosen links at layer 0 (what it found on insert)
    set<int> focus_nbr0;
    for (auto& e : snap.edges)
        if (e.level == 0 && e.from == focus)
            focus_nbr0.insert(e.to);

    cout << "focus node " << focus << " at level " << focus_lvl
         << ", " << focus_nbr0.size() << " links it owns at layer 0\n";

    /* ---------------- draw ---------------- */
    SVG svg;
    const int top = snap.max_level;

    // defs: hatch fill for ordinary nodes
    svg.raw(
        "<defs>\n"
        "<pattern id='hatch' width='7' height='7' patternUnits='userSpaceOnUse' patternTransform='rotate(35)'>\n"
        "  <rect width='7' height='7' fill='white'/>\n"
        "  <line x1='0' y1='0' x2='0' y2='7' stroke='#19b7d6' stroke-width='2'/>\n"
        "</pattern>\n"
        "<pattern id='hatchblue' width='7' height='7' patternUnits='userSpaceOnUse' patternTransform='rotate(35)'>\n"
        "  <rect width='7' height='7' fill='white'/>\n"
        "  <line x1='0' y1='0' x2='0' y2='7' stroke='#2b4cff' stroke-width='2'/>\n"
        "</pattern>\n"
        "</defs>\n");

    // draw from the top layer down, so lower (nearer) planes sit in front
    for (int L = top; L >= 0; L--) {
        // plane outline
        vector<P2> corners = { project(0,0,L), project(1,0,L), project(1,1,L), project(0,1,L) };
        svg.poly(corners, "fill='white' fill-opacity='0.02' stroke='#111' stroke-width='2.5'");

        // layer label, along the plane's slant
        double ang = atan2(AY, AX) * 180.0 / M_PI;
        P2 lab = project(1.03, 0.62, L);
        svg.text(lab, "layer " + to_string(L),
                 "font-family='Georgia, serif' font-style='italic' font-size='34' fill='#111' "
                 "transform='rotate(" + to_string(ang) + " " + to_string(lab.x) + " " + to_string(lab.y) + ")'");
        // reserve room for the rotated label so the viewBox doesn't clip it
        double ar = ang * M_PI / 180.0;
        svg.seen({lab.x + 160 * cos(ar), lab.y + 160 * sin(ar) + 12});

        // edges on this layer (dedup directed pairs)
        set<pair<int,int>> drawn;
        for (auto& e : snap.edges) {
            if (e.level != L) continue;
            int a = min(e.from, e.to), b = max(e.from, e.to);
            if (!drawn.insert({a,b}).second) continue;
            auto [ua,va] = uv(e.from); auto [ub,vb] = uv(e.to);
            bool hot = (e.from == focus || e.to == focus);
            svg.line(project(ua,va,L), project(ub,vb,L),
                     hot ? "stroke='#2b4cff' stroke-width='3.5' stroke-linecap='round'"
                         : "stroke='#cad2da' stroke-width='1.8'");
        }

        // nodes present on this layer (soft shadow first, so they lift off the plane)
        for (auto& n : snap.nodes) {
            if (n.level < L) continue;
            auto [u,v] = uv(n.id);
            P2 c = project(u, v, L);
            svg.ellipse({c.x + 3, c.y + 6}, 22, 12, "fill='#000' fill-opacity='0.12'");
            if (n.id == focus)
                svg.ellipse(c, 23, 13, "fill='#1b1bdc' stroke='#0a0a6e' stroke-width='2'");
            else if (focus_nbr0.count(n.id) && L == 0)
                svg.ellipse(c, 23, 13, "fill='#ffe11a' stroke='#111' stroke-width='2' stroke-dasharray='5 3'");
            else
                svg.ellipse(c, 22, 12, "fill='url(#hatch)' stroke='#111' stroke-width='2'");
        }

        // ghost marker for the focus node on layers above where it lives
        if (L > focus_lvl) {
            auto [u,v] = uv(focus);
            svg.ellipse(project(u,v,L), 23, 13,
                        "fill='none' stroke='#2b4cff' stroke-width='2.5' stroke-dasharray='6 5'");
        }
    }

    // dotted vertical line through the focus column, top plane to layer 0
    {
        auto [u,v] = uv(focus);
        svg.line(project(u,v,top), project(u,v,0), "stroke='#444' stroke-width='2' stroke-dasharray='2 6'");
    }

    /* ---- title + parameter note, placed above everything ---- */
    P2 titleAt = { svg.minx + 10, svg.miny - 70 };
    svg.text(titleAt, "insert a vector at layer " + to_string(focus_lvl),
             "font-family='Georgia, serif' font-size='40' font-weight='bold' fill='#111'");
    svg.text({titleAt.x, titleAt.y + 42},
             "M = 3 &#183; up to 6 links at layer 0, 3 per layer above &#183; cosine distance on 2D embeddings",
             "font-family='Georgia, serif' font-size='22' fill='#444'");
    svg.seen(titleAt); svg.seen({titleAt.x, titleAt.y + 42});

    /* ---- legend ---- */
    {
        double lx = svg.minx + 10, ly = svg.maxy + 52;
        auto chip = [&](double x, double y, const string& fill, const string& dash, const string& label) {
            svg.ellipse({x+14, y-5}, 15, 9, "fill='" + fill + "' stroke='#111' stroke-width='2'" +
                        (dash.empty() ? "" : " stroke-dasharray='" + dash + "'"));
            svg.text({x+40, y}, label, "font-family='Georgia, serif' font-size='20' fill='#222'");
        };
        chip(lx,       ly, "#1b1bdc", "",    "inserted vector");
        chip(lx + 220, ly, "#ffe11a", "5 3", "new neighbor at layer 0");
        chip(lx + 500, ly, "url(#hatch)", "", "existing vector");
    }

    /* ---- wrap up with a padded viewBox ---- */
    double pad = 40;
    double x = svg.minx - pad, y = svg.miny - pad;
    double w = (svg.maxx - svg.minx) + 2*pad, h = (svg.maxy - svg.miny) + 2*pad;
    ofstream out("hnsw.svg");
    out << "<svg xmlns='http://www.w3.org/2000/svg' viewBox='"
        << x << " " << y << " " << w << " " << h << "' width='" << (int)w << "' height='" << (int)h << "'>\n";
    out << "<rect x='" << x << "' y='" << y << "' width='" << w << "' height='" << h << "' fill='white'/>\n";
    out << svg.body;
    out << "</svg>\n";
    cout << "wrote hnsw.svg (" << (int)w << "x" << (int)h << ")\n";
    return 0;
}
