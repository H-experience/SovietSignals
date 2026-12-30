// Runs the engine on made-up networks laid out in memory like the game's.
// Checks: no two trains on the same piece or switch, and every train keeps arriving.
#include "../src/engine.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <algorithm>
#include <queue>
#include <random>
#include <string>
using namespace ss;
typedef std::vector<P> VP;
static P blob(size_t n) { return (P)calloc(1, n); }
static void push(P o, size_t off, P x) {
    Vec &v = vec(o, off); int n = v.size(); P *b = (P *)malloc((n + 1) * 8);
    if (n) memcpy(b, v.b, size_t(n) * 8); b[n] = x; free(v.b); v.b = b; v.e = v.cap = b + n + 1;
}
static void setv(P o, size_t off, const VP &x) { Vec &v = vec(o, off); free(v.b); v.b = (P *)malloc(x.size() * 8 + 8); if (x.size()) memcpy(v.b, x.data(), x.size() * 8); v.e = v.cap = v.b + x.size(); }
struct Pt6 { float x, y, z, d[3]; };
struct Net {
    VP hubs, frags, signals; Vec sigVec{};
    P hub(float x, float z) { P h = blob(0xe8); at<int>(h, 0) = hubs.size(); at<float>(h, 4) = x; at<float>(h, 12) = z; hubs.push_back(h); return h; }
    P rail(P a, P b, bool station = false) {
        P f = blob(0x338); at<P>(f, 0x20) = a; at<P>(f, 0x28) = b;
        Pt6 *p = (Pt6 *)calloc(2, sizeof(Pt6));
        p[0].x = at<float>(a, 4); p[0].z = at<float>(a, 12); p[1].x = at<float>(b, 4); p[1].z = at<float>(b, 12);
        at<Pt6 *>(f, 8) = p; at<Pt6 *>(f, 16) = p + 2;
        at<float>(f, 0x11c) = std::hypot(p[0].x - p[1].x, p[0].z - p[1].z); at<int>(f, 0x12c) = station ? 2 : 1;
        push(a, 0x10, b); push(a, 0x28, f); push(b, 0x10, a); push(b, 0x28, f); frags.push_back(f);
        if (station) { // like the game: a building with one connection, both end hubs know it
            P house = blob(0xa20), con = blob(0x60); at<P>(con, 0x20) = f; at<P>(house, 0xa10) = con;
            for (P h : {a, b}) { push(h, 0x70, house); at<int *>(h, 0x88) = (int *)calloc(1, 4); at<int *>(h, 0xa0) = new int(-1); }
        }
        return f;
    }
    void cross(P f, P g) { for (int k = 0; k < 2; k++, std::swap(f, g)) { P *c = (P *)calloc(3, 8); c[0] = g; at<P *>(f, 0xa0) = c; at<P *>(f, 0xa8) = c + 3; } }
    // signal at hub h for trains that come from `from`; kind 'o' one-way, 'p' path, 't' old two-way
    void sig(P h, P from, char kind) {
        P s = blob(0x2a8); at<P>(s, 8) = h; at<P>(h, 0xb8) = s; bool b = vec(h, 0x10).size() > 1 && vec(h, 0x10)[1] == from;
        at<int>(s, 0x14) = kind == 'o' ? (b ? 2 : 1) : 0; at<char>(s, 0x1aa) = kind == 'p' ? (b ? 3 : 2) : 0;
        signals.push_back(s);
    }
};
struct Step { P f, a, b; };
struct Train { P v; std::deque<Step> on; float pos = 0, len = 0, wait = 0; P dest = nullptr; int arrivals = 0; double lastArrival = 0; std::vector<P> stops; size_t k = 0; };
static std::vector<Train> T; static Net N; static Engine E; static std::mt19937 rng(1);
static bool allowed(P h, P from) { P s = at<P>(h, 0xb8); if (!s) return true; int t = at<int>(s, 0x14); return t == 0 || facing(s, h, from); }
static bool isMetro(P) { return false; }
static Train *of(P v) { for (auto &t : T) if (t.v == v) return &t; return nullptr; }
// shortest way with a penalty for occupied track; state = (hub, came from)
static bool route(Train &t, P from, P prev, P destFrag, VP &nodes, VP &frags) {
    struct Q { float c; P h, p; bool operator<(const Q &o) const { return c > o.c; } };
    std::map<std::pair<P, P>, std::pair<float, std::pair<P, P>>> best; std::map<std::pair<P, P>, P> via;
    std::priority_queue<Q> q; q.push({0, from, prev}); best[{from, prev}] = {0, {nullptr, nullptr}};
    while (!q.empty()) {
        Q c = q.top(); q.pop(); if (best[{c.h, c.p}].first < c.c) continue;
        P vf = via.count({c.h, c.p}) ? via[{c.h, c.p}] : nullptr;
        if (vf == destFrag) {
            std::vector<P> rn, rf; std::pair<P, P> s{c.h, c.p};
            while (via.count(s)) { rn.push_back(s.first); rf.push_back(via[s]); s = best[s].second; }
            for (size_t i = rn.size(); i--;) { nodes.push_back(rn[i]); frags.push_back(rf[i]); } return true;
        }
        if (vf && at<int>(vf, 0x12c) == 2) continue; // no running through other platforms
        Vec &n = vec(c.h, 0x10), &f = vec(c.h, 0x28);
        for (int i = 0; i < n.size(); i++) {
            if (n[i] == c.p) continue;
            if (!allowed(c.h, c.p)) continue;
            if (n.size() > 2) { // sharp corner?
                float ax = at<float>(c.h, 4) - at<float>(c.p, 4), az = at<float>(c.h, 12) - at<float>(c.p, 12), bx = at<float>(n[i], 4) - at<float>(c.h, 4), bz = at<float>(n[i], 12) - at<float>(c.h, 12);
                if (ax * bx + az * bz <= 0.05f * std::hypot(ax, az) * std::hypot(bx, bz)) continue;
            }
            float w = at<float>(f[i], 0x11c); Vec &on = vec(f[i], 0x38); for (int k = 0; k < on.size(); k++) if (on[k] != t.v) w += 300;
            std::pair<P, P> key{n[i], c.h}; float nc = c.c + w;
            if (!best.count(key) || best[key].first > nc) { best[key] = {nc, {c.h, c.p}}; via[key] = f[i]; q.push({nc, n[i], c.h}); }
        }
    }
    return false;
}
static void occupy(Train &t) {
    float need = t.len - t.pos; size_t keep = 1; for (size_t i = t.on.size() - 1; i-- > 0 && need > 0;) { need -= at<float>(t.on[i].f, 0x11c); keep++; }
    for (P f : N.frags) { Vec &v = vec(f, 0x38); VP o; for (int i = 0; i < v.size(); i++) if (v[i] != t.v) o.push_back(v[i]); if ((int)o.size() != v.size()) setv(f, 0x38, o); }
    while (t.on.size() > keep) t.on.pop_front();
    for (auto &s : t.on) { Vec &v = vec(s.f, 0x38); if (!v.size() || v.e[-1] != t.v) push(s.f, 0x38, t.v); }
    at<P>(t.v, 0x798) = t.on.back().f; at<float>(t.v, 0x7a4) = t.pos;
}
static bool newRoute(Train &t, bool mayTurn) {
    Step h = t.on.back(); VP n{h.a, h.b}, f{h.f};
    if (route(t, h.b, h.a, t.dest, n, f)) goto ok;
    if (mayTurn) {
        float total = 0; for (auto &s : t.on) total += at<float>(s.f, 0x11c);
        float tail = total - at<float>(h.f, 0x11c) + t.pos - t.len; // metres from the start of the first piece
        std::deque<Step> r; for (auto &s : t.on) r.push_front({s.f, s.b, s.a});
        Step nh = r.back(); n = {nh.a, nh.b}; f = {nh.f};
        if (route(t, nh.b, nh.a, t.dest, n, f)) { t.on = r; t.pos = at<float>(nh.f, 0x11c) - std::max(0.f, tail); occupy(t); goto ok; }
    }
    return false;
ok:
    if (f.size() > 1) { n.pop_back(); f.pop_back(); } // the game's route ends in front of the platform
    setv(t.v, 0x6a0, n); setv(t.v, 0x6b8, f); at<int>(t.v, 0x700) = 1; return true;
}
static void calcRoute(P v) { newRoute(*of(v), false); }
static Train &train(P start, float len, VP stops) {
    P v = blob(0x2000), ty = blob(0x9800); at<float>(ty, 0x7aa4) = len; at<P>(v, 0x1748) = ty; at<P>(v, 0x390) = v; at<int>(v, 4) = T.size();
    Train t; t.v = v; t.len = len; t.stops = stops; t.on.push_back({start, at<P>(start, 0x20), at<P>(start, 0x28)}); t.pos = at<float>(start, 0x11c) - 1; T.push_back(t);
    occupy(T.back()); return T.back();
}
static const char *fault; 
static void check(const char *name, double time) {
    for (P f : N.frags) if (vec(f, 0x38).size() > 1) { printf("%s: two trains on piece %d-%d at %.0f\n", name, at<int>(at<P>(f, 0x20), 0), at<int>(at<P>(f, 0x28), 0), time); fault = "collision"; return; }
    for (P h : N.hubs) { P who = nullptr; for (auto &t : T) for (size_t i = 0; i + 1 < t.on.size(); i++) if (t.on[i].b == h) { if (who && who != t.v) { printf("%s: two trains across switch %d at %.0f\n", name, at<int>(h, 0), time); fault = "switch"; return; } who = t.v; } }
}
static int run(const char *name, double hours, double starve, bool verbose = false) {
    fault = nullptr; Vec vs{}; VP all; for (auto &t : T) all.push_back(t.v); vs.b = all.data(); vs.e = vs.b + all.size();
    E = Engine(); E.hooks = {isMetro, calcRoute, nullptr}; E.vehicles = &vs;
    Vec sv; sv.b = N.signals.data(); sv.e = sv.b + N.signals.size();
    const float dt = 0.25f, speed = 16; double time = 0; double worst = 0;
    for (; time < hours * 3600 && !fault; time += dt) {
        E.newFrame(dt); std::vector<int> order(T.size()); for (size_t i = 0; i < T.size(); i++) order[i] = i; std::shuffle(order.begin(), order.end(), rng);
        for (int i : order) {
            Train &t = T[i]; worst = std::max(worst, time - t.lastArrival);
            if (time - t.lastArrival > starve) { fault = "starved"; printf("%s: train %d has not arrived for %.0f s, on %d-%d\n", name, i, starve, at<int>(t.on.back().a, 0), at<int>(t.on.back().b, 0)); break; }
            if (t.wait > 0) { t.wait -= dt; continue; }
            if (!t.dest) { t.dest = t.stops[t.k++ % t.stops.size()]; if (t.on.back().f == t.dest) { t.dest = nullptr; continue; } if (!newRoute(t, true)) { printf("%s: no route\n", name); fault = "route"; break; } }
            float go = speed * dt;
            while (go > 0) {
                int &ix = at<int>(t.v, 0x700); Vec &n = vec(t.v, 0x6a0), &f = vec(t.v, 0x6b8); float L = at<float>(t.on.back().f, 0x11c);
                bool ok = E.mayPass(t.v);
                { Vec &f2 = vec(t.v, 0x6b8); if (f2.b != f.b) {} }
                if (t.on.back().f == t.dest) { float st = std::min(go, L - 1 - t.pos); t.pos += st; go = 0; if (t.pos >= L - 1.01) { t.arrivals++; t.lastArrival = time; t.dest = nullptr; t.wait = 30 + rng() % 40; } break; }
                if (!ok && t.pos > L - 3) break;
                float st = std::min(go, 1.5f); go -= st; t.pos += st;
                if (t.pos >= L) {
                    t.pos -= L; P h = n[ix];
                    if (ix < f.size()) t.on.push_back({f[ix], h, n[ix + 1]});
                    else t.on.push_back({t.dest, h, at<P>(t.dest, 0x20) == h ? at<P>(t.dest, 0x28) : at<P>(t.dest, 0x20)});
                    ix++;
                }
                occupy(t);
            }
            occupy(t);
        }
        if (!fault) check(name, time);
        if (fmod(time, 60) < dt) E.lamps(sv);
    }
    int total = 0, least = 1 << 30; for (auto &t : T) { total += t.arrivals; least = std::min(least, t.arrivals); }
    printf("%-34s %s  arrivals %5d  least %4d  longest gap %5.0f s  granted %llu gaveUp %llu freeRun %llu\n", name, fault ? "FAIL" : "ok  ", total, least, worst, (unsigned long long)E.stats.granted, (unsigned long long)E.stats.gaveUp, (unsigned long long)E.stats.freeRun);
    if (fault || verbose) for (size_t i = 0; i < T.size(); i++) { auto &t = T[i]; auto w = E.waits.find(t.v); printf("   train %zu len %.0f on %d-%d pos %.0f/%.0f idx %d arrivals %d%s\n", i, t.len, at<int>(t.on.back().a, 0), at<int>(t.on.back().b, 0), t.pos, at<float>(t.on.back().f, 0x11c), at<int>(t.v, 0x700), t.arrivals, w == E.waits.end() ? "" : (std::string(" waits, reason ") + std::to_string(w->second.why)).c_str()); }
    return fault ? 1 : 0;
}
static void reset() { T.clear(); N = Net(); T.reserve(64); }

// End station with `np` platforms and a double-track throat. dir: +1 station lies to the right.
static VP station(float x, float z, int dir, int np, float plat, P &in, P &out, char exitSignals) {
    P sw = N.hub(x, z), sw2 = N.hub(x + dir * 60, z), a = N.hub(x - dir * 60, z - 5), b = N.hub(x - dir * 60, z + 5); // a: arriving, b: leaving
    N.rail(a, sw); N.rail(b, sw); N.rail(sw, sw2); VP r;
    for (int i = 0; i < np; i++) { P p = N.hub(x + dir * 160, z + (i - np / 2.f) * 8), e = N.hub(x + dir * (160 + plat), z + (i - np / 2.f) * 8); N.rail(sw2, p); if (exitSignals) N.sig(p, e, exitSignals); r.push_back(N.rail(p, e, true)); if (exitSignals) { Vec &v = vec(p, 0x10); P s = at<P>(p, 0xb8); bool bb = v[1] == e; at<char>(s, 0x1aa) = exitSignals == 'p' ? (bb ? 3 : 2) : 0; } }
    in = a; out = b; return r;
}
static P line(P from, P to, int pieces, char kind) { // one-way track with signals between the pieces; returns nothing useful
    P prev = from; for (int i = 1; i <= pieces; i++) { float k = float(i) / pieces; P h = i == pieces ? to : N.hub(at<float>(from, 4) * (1 - k) + at<float>(to, 4) * k, at<float>(from, 12) * (1 - k) + at<float>(to, 12) * k); N.rail(prev, h); if (kind && i < pieces) N.sig(h, prev, kind); prev = h; } return prev;
}
static int terminus(int np, int trains, char exitSig, float len) {
    reset(); P in1, out1, in2, out2; VP A = station(0, 0, -1, np, 200, in1, out1, exitSig), B = station(5000, 0, 1, np, 200, in2, out2, exitSig);
    // the station's own helper mirrors, so arriving tracks connect to the other station's leaving tracks
    line(out1, in2, 8, 'o'); line(out2, in1, 8, 'o'); N.sig(in1, vec(in1, 0x10)[1], 'o'); N.sig(in2, vec(in2, 0x10)[1], 'o');
    VP all = A; all.insert(all.end(), B.begin(), B.end());
    for (int i = 0; i < trains; i++) { P s = all[i]; VP st; for (int k = 0; k < 6; k++) st.push_back(k % 2 == (i < np ? 1 : 0) ? A[rng() % np] : B[rng() % np]); train(s, len, st); }
    char nm[80]; snprintf(nm, 80, "terminus %d platforms %d trains %c", np, trains, exitSig ? exitSig : '-'); return run(nm, 6, 5400);
}
static int crossing(float len) { // two double lines cross on the level
    reset(); VP plats; float L = 2000;
    auto way = [&](float x0, float z0, float x1, float z1) { VP hs; float d[] = {0, .3f, .465f, .535f, .7f, 1}; P prev = nullptr; std::vector<P> fr; for (float k : d) { P h = N.hub(x0 + (x1 - x0) * k, z0 + (z1 - z0) * k); if (prev) fr.push_back(N.rail(prev, h, prev == hs[0] && hs.size() == 1)); if (prev && k > .2f && k < .9f) N.sig(h, prev, 'o'); hs.push_back(h); prev = h; } return std::make_pair(hs, fr); };
    auto e = way(-L, 5, L, 5), w = way(L, -5, -L, -5), s = way(5, -L, 5, L), n = way(-5, L, -5, -L);
    N.rail(e.first.back(), w.first[0]); N.rail(w.first.back(), e.first[0]); N.rail(s.first.back(), n.first[0]); N.rail(n.first.back(), s.first[0]);
    for (auto *h : {&e, &w}) for (auto *v : {&s, &n}) { P f = h->second[2], g = v->second[2]; // several crossings per piece
            for (int k = 0; k < 2; k++, std::swap(f, g)) { P *b = at<P *>(f, 0xa0); int c = b ? int(at<P *>(f, 0xa8) - b) : 0; P *x = (P *)calloc(c + 3, 8); if (c) memcpy(x, b, c * 8); x[c] = g; at<P *>(f, 0xa0) = x; at<P *>(f, 0xa8) = x + c + 3; } }
    train(e.second[0], len, {w.second[0], e.second[0]}); train(w.second[0], len, {e.second[0], w.second[0]}); train(s.second[0], len, {n.second[0], s.second[0]}); train(n.second[0], len, {s.second[0], n.second[0]});
    return run("level crossing of two double lines", 6, 3600);
}
static int singleLine(int trains, float len, char kind) { // single track, two passing loops, signals at the loop ends
    reset(); VP A, B; P a = N.hub(0, 0), prev = a; for (int i = 0; i < 3; i++) { P p = N.hub(-100, i * 8 - 8), e = N.hub(-350, i * 8 - 8); N.rail(p, a); A.push_back(N.rail(p, e, true)); if (kind == 't') N.sig(p, e, 't'); else N.sig(p, e, 'p'); }
    for (int l = 0; l < 2; l++) { float x = 1500 + l * 2000; P m = N.hub(x - 900, 0); N.rail(prev, m); P s = N.hub(x, 0), t = N.hub(x + 500, 0); N.rail(m, s);
        for (int k = 0; k < 2; k++) { float z = k ? 6 : -6; P u = N.hub(x + 80, z), v = N.hub(x + 420, z); N.rail(s, u); N.rail(u, v); N.rail(v, t); N.sig(u, v, kind); N.sig(v, u, kind); } prev = t; }
    P b = N.hub(5000, 0); P m = N.hub(4500, 0); N.rail(prev, m); N.rail(m, b); for (int i = 0; i < 3; i++) { P p = N.hub(5100, i * 8 - 8), e = N.hub(5350, i * 8 - 8); N.rail(b, p); B.push_back(N.rail(p, e, true)); N.sig(p, e, kind); }
    for (int i = 0; i < trains; i++) { bool left = i % 2 == 0; VP &from = left ? A : B, &to = left ? B : A; train(from[i / 2], len, {to[i / 2], from[i / 2]}); }
    char nm[80]; snprintf(nm, 80, "single line %d trains len %.0f %c", trains, len, kind); return run(nm, 8, 7200);
}
// Ring of junctions, each with a two-platform stop on a branch; short pieces between switches and
// signals closer to the switch than a train is long, so the no-blocking rule has to work.
static int ring(int seed, int stations, int trains, float len) {
    reset(); rng.seed(seed); VP plats, in, out; const float R = 250.f * stations; const float pi = 3.14159265f;
    for (int i = 0; i < stations; i++) { // outer ring runs clockwise, stations hang between out-switch and in-switch
        auto at2 = [&](float ang, float r) { return N.hub(std::cos(ang) * r, std::sin(ang) * r); }; float a = 2 * pi * i / stations, d = 1.f / stations;
        P s1 = at2(a, R), s2 = at2(a + d * 2.4f, R), mid = at2(a + d * 1.2f, R + 20); in.push_back(s1); out.push_back(s2);
        P m1 = at2(a + d * .2f, R + 1), m2 = at2(a + d * 2.2f, R + 1); N.rail(s1, m1); N.rail(m2, s2); N.rail(m1, mid); N.rail(mid, m2); N.sig(mid, m1, 'o');
        for (int k = 0; k < 2; k++) { float r = R - 30 - k * 8; P u = at2(a + d * .7f, r), v = at2(a + d * 1.7f, r); N.rail(m1, u); plats.push_back(N.rail(u, v, true)); N.sig(v, u, 'o'); N.rail(v, m2); }
    }
    for (int i = 0; i < stations; i++) { P a = out[i], b = in[(i + 1) % stations]; float ax = at<float>(a, 4), az = at<float>(a, 12), bx = at<float>(b, 4), bz = at<float>(b, 12); P prev = a; float ks[] = {float(.02 + (rng() % 10) / 100.), .5f, .95f};
        for (float k : ks) { P h = N.hub(ax + (bx - ax) * k, az + (bz - az) * k); N.rail(prev, h); N.sig(h, prev, 'o'); prev = h; } N.rail(prev, b); }
    for (int i = 0; i < trains; i++) { VP st; for (int k = 0; k < 7; k++) st.push_back(plats[rng() % plats.size()]); P s = plats[i * 2 % plats.size() + (i * 2 >= (int)plats.size())]; train(s, len, st); }
    char nm[80]; snprintf(nm, 80, "ring seed %d, %d stops %d trains %.0f m", seed, stations, trains, len); return run(nm, 5, 7200);
}
int main() {
    int bad = 0;
    for (int np : {2, 4}) for (char x : {char(0), 'p', 't'}) for (int t : {np, np * 2 - 1}) bad += terminus(np, t, x, 150);
    bad += terminus(3, 3, 0, 80); bad += crossing(150); bad += crossing(60);
    // five trains overfill this line (two loops, every train has its fixed platform): no signalling can solve that
    for (char k : {'p', 't'}) for (int t : {2, 3, 4}) bad += singleLine(t, 150, k);
    for (int seed = 1; seed <= 20; seed++) for (char k : {'p', 't'}) for (int t : {3, 4}) { rng.seed(seed); bad += singleLine(t, 150, k); }
    for (int seed = 1; seed <= 24; seed++) bad += ring(seed, 4 + seed % 5, 3 + seed % 4, seed % 2 ? 120 : 260);
    printf(bad ? "%d FAILED\n" : "all passed\n", bad); return bad;
}
