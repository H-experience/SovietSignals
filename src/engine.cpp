#include "engine.h"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace ss {

// ---- offsets (Steam build 26953348) -------------------------------------------------
namespace V { // vehicle
constexpr size_t parent = 0x398, units = 0x3a0, working = 0x528, ignoreRed = 0x5e0, nodes = 0x6a0, frags = 0x6b8,
                 idx = 0x700, cur = 0x798, dist = 0x7a4, platform = 0x7a8, rerouteTimer = 0xc8c,
                 waitsFor = 0xce8, needRoute = 0xd78, type = 0x1748;
}
constexpr size_t TYPE_LENGTH = 0x7aa4;
namespace H { constexpr size_t buildings = 0x70, connection = 0x88, neighbours = 0x10, frags = 0x28, signal = 0xb8; }
namespace F {
constexpr size_t points = 0x8, a = 0x20, b = 0x28, platformOwner = 0x30, vehicles = 0x38, crossings = 0xa0, length = 0x11c, nettype = 0x12c;
}
namespace S { constexpr size_t type = 0x14, mode = 0x1aa; }

constexpr float LOOK = 25.f;      // the game brakes in the last 10 m before a signal
constexpr float APPROACH = 60.f;
constexpr float STOP_GAP = 4.f;   // trains stop 2 to 3 m before it
constexpr double PATIENCE = 60.;  // game seconds, only for trains between signals
constexpr float REROUTE = 10.f;
constexpr int WARMUP = 30;        // frames
constexpr int MAX_PIECES = 600;

static P headOf(P v) { P h = at<P>(v, V::parent); return h ? h : v; }

float trainLength(P t) {
    float l = at<P>(t, V::type) ? at<float>(at<P>(t, V::type), TYPE_LENGTH) : 0;
    Vec &u = vec(t, V::units);
    for (int i = 0; i < u.size(); i++)
        if (u[i] && at<P>(u[i], V::type)) l += at<float>(at<P>(u[i], V::type), TYPE_LENGTH);
    return l;
}

static P signalAt(P hub) {
    if (!hub) return nullptr;
    P s = at<P>(hub, H::signal);
    if (!s) return nullptr;
    int t = at<int>(s, S::type);
    return t >= 0 && t <= 2 ? s : nullptr; // 10 = waypoint, 5 = road sign
}

bool isPathSignal(P s) {
    unsigned char m = at<unsigned char>(s, S::mode);
    return at<int>(s, S::type) == 0 && (m == 2 || m == 3);
}

bool facing(P s, P hub, P from) {
    Vec &n = vec(hub, H::neighbours);
    if (n.size() < 2) return false;
    bool sideB = n[1] == from; // the game checks the second neighbour the same way
    int t = at<int>(s, S::type);
    if (t == 1) return !sideB;
    if (t == 2) return sideB;
    unsigned char m = at<unsigned char>(s, S::mode);
    if (m == 2) return !sideB;
    if (m == 3) return sideB;
    return true; // old two-way signal: controls both directions
}

static bool isRail(P f) { int n = at<int>(f, F::nettype); return n == 1 || n == 2; }
static bool junction(P hub) { return hub && vec(hub, H::frags).size() > 2; }

struct Pt { float x, y, z, d[3]; };
struct PtVec { Pt *b, *e, *cap; };
struct Cross { P frag; float rest[4]; };
struct CrossVec { Cross *b, *e, *cap; };

// The station track a route leads into. The route itself ends at the hub in front of it.
// H::connection is the platform a train arrives at. The list at 0xa0 is the one it leaves by when it runs through,
// and that one is -1 at a terminus.
static P platformAt(P hub) {
    if (!hub || !vec(hub, H::buildings).size()) return nullptr;
    P b = vec(hub, H::buildings)[0], kind = b ? at<P>(b, 0x318) : nullptr;
    if (!b || (kind && at<int>(kind, 0x368) == 0xf)) return nullptr; // 0xf: depot, trains disappear inside
    int *c = at<int *>(hub, H::connection);
    if (!c || *c < 0 || !at<P>(b, 0xa10)) return nullptr;
    P f = at<P>(at<P>(b, 0xa10) + size_t(*c) * 0x60, 0x20);
    return f && at<int>(f, F::nettype) == 2 ? f : nullptr;
}

static bool touches(P hub, P frag) {
    if (!hub) return false;
    Vec &v = vec(hub, H::frags);
    for (int i = 0; i < v.size(); i++) if (v[i] == frag) return true;
    return false;
}

// Metres from the last point where `x` crosses `f` to the end of `f` at hub `to`.
static float afterCrossing(P f, P x, P to) {
    PtVec &p = at<PtVec>(f, F::points), &q = at<PtVec>(x, F::points);
    int n = int(p.e - p.b), m = int(q.e - q.b);
    float len = at<float>(f, F::length), run = 0, last = -1;
    bool forward = at<P>(f, F::a) != to;
    for (int i = 0; i + 1 < n; i++) {
        Pt &a = p.b[i], &b = p.b[i + 1];
        float ax = b.x - a.x, az = b.z - a.z, seg = std::sqrt(ax * ax + az * az);
        for (int j = 0; j + 1 < m; j++) {
            Pt &c = q.b[j], &d = q.b[j + 1];
            float bx = d.x - c.x, bz = d.z - c.z, den = ax * bz - az * bx;
            if (std::fabs(den) < 1e-6f) continue;
            float t = ((c.x - a.x) * bz - (c.z - a.z) * bx) / den, u = ((c.x - a.x) * az - (c.z - a.z) * ax) / den;
            if (t < 0 || t > 1 || u < 0 || u > 1) continue;
            float s = run + seg * t;
            if (last < 0 || (forward ? s > last : s < last)) last = s;
        }
        run += seg;
    }
    if (last < 0) return 0;
    return std::max(0.f, forward ? len - last : last);
}

// ---- reservations -------------------------------------------------------------------
void Engine::clear() { res.clear(); waits.clear(); aliveSet.clear(); aliveFrame = 0; warmup = WARMUP; frame = 1; }

void Engine::newFrame(float s) {
    frame++;
    gs = s;
    if (s > 0 && warmup > 0) warmup--;
    if (frame % 600 == 0) {
        res.erase(std::remove_if(res.begin(), res.end(), [&](Reservation &r) { int f; return !alive(r.train) || (!reservedAhead(r, f) && !holdsPlatform(r)); }), res.end());
        for (auto it = waits.begin(); it != waits.end();) it = alive(it->first) ? std::next(it) : waits.erase(it);
    }
}

bool Engine::alive(P t) {
    if (!vehicles) return true;
    if (aliveFrame != frame) {
        aliveFrame = frame;
        aliveSet.clear();
        for (int i = 0; i < vehicles->size(); i++) aliveSet[(*vehicles)[i]] = 1;
    }
    return aliveSet.count(t) != 0;
}

Reservation *Engine::find(P t) {
    for (auto &r : res) if (r.train == t) return &r;
    return nullptr;
}

void Engine::drop(P t) {
    for (size_t i = 0; i < res.size(); i++) if (res[i].train == t) { res.erase(res.begin() + i); return; }
}

// A reservation counts only as far as it still matches the train's route. That way a new route,
// a turned train or a removed track piece releases it without any extra bookkeeping.
int Engine::reservedAhead(const Reservation &r, int &from) const {
    Vec &f = vec(r.train, V::frags), &n = vec(r.train, V::nodes);
    int i = at<int>(r.train, V::idx), m = std::min(f.size(), n.size() - 1);
    from = i;
    if (i < 1 || i >= m) return 0;
    for (size_t p = 0; p < r.frags.size(); p++) {
        if (r.frags[p] != f[i]) continue;
        int k = 0;
        for (size_t q = p; q < r.frags.size(); q++, k++)
            if (i + k >= m || f[i + k] != r.frags[q] || n[i + k + 1] != r.to[q]) return 0;
        return k;
    }
    return 0;
}

bool Engine::holdsPlatform(const Reservation &r) const {
    if (!r.platform) return false;
    int from;
    if (reservedAhead(r, from)) return true;
    const int i = at<int>(r.train, V::idx), n = vec(r.train, V::nodes).size(); // on the last piece in front of it
    return i >= 1 && i == n - 1 && platformAt(vec(r.train, V::nodes)[i]) == r.platform;
}

// Collect the way from node i to the next place where this train can stand without blocking others.
Engine::Plan Engine::plan(P t, int i, bool firstSignalOnly, int after) {
    Plan p;
    Vec &n = vec(t, V::nodes), &f = vec(t, V::frags);
    const float need = trainLength(t) + STOP_GAP;
    float run = 1e9f, ahead = at<float>(at<P>(t, V::cur), F::length) - at<float>(t, V::dist);
    p.endNode = n.size() - 1;
    for (int j = i; j < f.size() && j + 1 < n.size() && j - i < MAX_PIECES; j++) {
        P a = n[j], b = n[j + 1], x = f[j];
        if (junction(a)) { p.hubs.push_back(a); p.hubDist.push_back(ahead); run = 0; }
        if (x) {
            ahead += at<float>(x, F::length);
            p.frags.push_back(x);
            float rest = -1;
            CrossVec &c = at<CrossVec>(x, F::crossings);
            for (Cross *q = c.b; q != c.e; q++) {
                if (!q->frag || !isRail(q->frag) || touches(a, q->frag) || touches(b, q->frag)) continue;
                p.crossings.push_back(q->frag);
                float r = afterCrossing(x, q->frag, b);
                if (rest < 0 || r < rest) rest = r;
            }
            run = rest >= 0 ? rest : run + at<float>(x, F::length);
        } else {
            p.frags.push_back(nullptr);
        }
        p.to.push_back(b);
        p.endNode = j + 1;
        if (j + 2 >= n.size()) break;
        if (n[j + 2] == a) break; // the route turns back here
        P s = signalAt(b);
        if (s && facing(s, b, a)) {
            p.anySignal = true;
            if (firstSignalOnly || (run >= need && j + 1 > after)) { p.endSignal = true; break; }
            stats.skippedSignals++;
        }
    }
    if (p.endNode == n.size() - 1 && !p.endSignal) {
        P end = n[p.endNode], x = platformAt(end);
        if (x && x != at<P>(t, V::cur) && !std::count(p.frags.begin(), p.frags.end(), x)) {
            p.platform = x;
            if (junction(end)) { p.hubs.push_back(end); p.hubDist.push_back(ahead); }
        }
    }
    return p;
}

static bool has(const std::vector<P> &v, P x) { return std::find(v.begin(), v.end(), x) != v.end(); }

P Engine::conflict(P t, const Plan &p, int &why, bool between) {
    std::unordered_set<P> mine, wide;
    for (P f : p.frags) if (f) { mine.insert(f); wide.insert(f); }
    for (P f : p.crossings) wide.insert(f);

    auto standing = [&](const std::vector<P> &list) -> P {
        for (P f : list) {
            if (!f) continue;
            Vec &v = vec(f, F::vehicles);
            for (int k = 0; k < v.size(); k++) if (v[k] && headOf(v[k]) != t) return headOf(v[k]);
        }
        return nullptr;
    };
    why = OCCUPIED;
    if (P o = standing(p.frags)) return o;
    if (P o = standing(p.crossings)) return o;
    if (p.platform) if (P o = standing({p.platform})) return o;

    // a train that stands across a switch on two other branches
    why = SWITCH;
    for (P h : p.hubs) {
        Vec &v = vec(h, H::frags);
        std::vector<P> seen;
        for (int k = 0; k < v.size(); k++) {
            if (!v[k]) continue;
            std::vector<P> here;
            Vec &on = vec(v[k], F::vehicles);
            for (int q = 0; q < on.size(); q++) {
                P o = on[q] ? headOf(on[q]) : nullptr;
                if (o && o != t && !has(here, o)) here.push_back(o);
            }
            for (P o : here) { if (has(seen, o)) return o; }
            seen.insert(seen.end(), here.begin(), here.end());
        }
    }

    // A train rolls up to this switch with no signal in between (after loading a save, for example). It cannot
    // wait clear of the switch, and the game stops trains for others beside their track: let it go first.
    for (size_t h = 0; h < p.hubs.size(); h++) {
        Vec &v = vec(p.hubs[h], H::frags);
        for (int k = 0; k < v.size(); k++) {
            if (!v[k] || mine.count(v[k]) || v[k] == at<P>(t, V::cur) || at<int>(v[k], F::nettype) != 1) continue;
            Vec &on = vec(v[k], F::vehicles);
            for (int q = 0; q < on.size(); q++) {
                P o = on[q];
                if (!o || o == t || at<P>(o, V::parent) || at<P>(o, V::cur) != v[k] || at<P>(o, V::working)) continue;
                Vec &nodes = vec(o, V::nodes);
                const int i = at<int>(o, V::idx);
                if (i < 1 || i >= nodes.size() || nodes[i] != p.hubs[h]) continue;
                if (i + 1 < nodes.size() && nodes[i - 1] == nodes[i + 1]) continue;
                P s = signalAt(p.hubs[h]);
                if (s && facing(s, p.hubs[h], nodes[i - 1])) continue;
                const float left = at<float>(v[k], F::length) - at<float>(o, V::dist);
                if (left > APPROACH || (between && (left > p.hubDist[h] || (left == p.hubDist[h] && at<int>(o, 4) > at<int>(t, 4))))) continue;
                return o;
            }
        }
    }

    for (auto &r : res) {
        if (r.train == t || !alive(r.train)) continue;
        why = RESERVED;
        if (p.platform && p.platform == r.platform && holdsPlatform(r)) return r.train;
        int from, k = reservedAhead(r, from);
        if (!k) continue;
        Vec &of = vec(r.train, V::frags), &on = vec(r.train, V::nodes);
        for (int q = from; q < from + k; q++) {
            why = RESERVED;
            if (of[q]) {
                if (wide.count(of[q])) return r.train;
                CrossVec &c = at<CrossVec>(of[q], F::crossings);
                for (Cross *x = c.b; x != c.e; x++)
                    if (x->frag && mine.count(x->frag) && has(p.crossings, of[q])) return r.train;
            }
            why = SWITCH;
            if (q < on.size() && junction(on[q]) && has(p.hubs, on[q])) return r.train;
        }
    }
    why = FREE;
    return nullptr;
}

// Can trains from the other side still get past the place where we want to wait? That is so if a second track
// leads round it that is free, or used by trains coming the other way. Without this, trains of one direction
// could fill all tracks of a passing loop and nobody could move any more.
bool Engine::canBePassed(P t, const Plan &p) {
    Vec &n = vec(t, V::nodes), &f = vec(t, V::frags);
    int first = p.endNode - 1, last = p.endNode;
    while (first > 0 && !junction(n[first])) first--;
    while (last < n.size() - 1 && !junction(n[last])) last++;
    if (!junction(n[first]) || !junction(n[last]) || first == last) return false;
    float own = 0;
    std::unordered_set<P> ours;
    for (int j = first; j < last && j < f.size(); j++) if (f[j]) { ours.insert(f[j]); own += at<float>(f[j], F::length); }
    if (first > 0 && first - 1 < f.size()) ours.insert(f[first - 1]); // not back where we came from

    auto sameWay = [&](P x, P from) { // a train on x, or with x reserved, that goes in our direction or stands still
        Vec &v = vec(x, F::vehicles);
        auto goes = [&](P o) {
            Vec &on = vec(o, V::nodes), &of = vec(o, V::frags);
            for (int q = std::max(0, at<int>(o, V::idx) - 1); q < of.size() && q < on.size(); q++) if (of[q] == x) return on[q] == from;
            return true;
        };
        for (int k = 0; k < v.size(); k++) if (v[k] && headOf(v[k]) != t && goes(headOf(v[k]))) return true;
        for (auto &r : res) {
            if (r.train == t || !alive(r.train)) continue;
            int from2, k = reservedAhead(r, from2);
            for (int q = from2; q < from2 + k; q++) if (vec(r.train, V::frags)[q] == x && goes(r.train)) return true;
        }
        return false;
    };
    struct Step { P hub, from; float run; };
    std::vector<Step> todo{{n[first], nullptr, 0}};
    std::unordered_set<P> seen{n[first]};
    for (size_t q = 0; q < todo.size() && q < 200; q++) {
        Step s = todo[q];
        Vec &nb = vec(s.hub, H::neighbours), &fr = vec(s.hub, H::frags);
        for (int k = 0; k < fr.size() && k < nb.size(); k++) {
            P x = fr[k], next = x ? (at<P>(x, F::a) == s.hub ? at<P>(x, F::b) : at<P>(x, F::a)) : nullptr;
            if (!next || ours.count(x) || next == s.from || at<int>(x, F::nettype) != 1) continue;
            float run = s.run + at<float>(x, F::length);
            if (run > own * 2 + 300 || (next != n[last] && seen.count(next))) continue;
            P sg = signalAt(s.hub); // must be open for a train that comes from `next`
            if (s.from && sg && at<int>(sg, S::type) != 0 && !facing(sg, s.hub, next)) continue;
            if (sameWay(x, s.hub)) continue;
            if (next == n[last]) return true;
            seen.insert(next);
            todo.push_back({next, s.hub, run});
        }
    }
    return false;
}

// Will another train want to come back over the track we take to this stopping place?
P Engine::oncoming(P t, const Plan &p) {
    if (!p.endSignal || !vehicles) return nullptr;
    Vec &n = vec(t, V::nodes), &f = vec(t, V::frags);
    if (at<int>(signalAt(n[p.endNode]), S::type) != 0) return nullptr; // one-way line, nobody can come
    std::unordered_map<P, P> ours; // piece -> the hub we enter it from
    for (int j = std::max(1, at<int>(t, V::idx)); j < p.endNode; j++) if (f[j]) ours[f[j]] = n[j];
    if (ours.empty()) return nullptr;
    for (int k = 0; k < vehicles->size(); k++) {
        P o = (*vehicles)[k];
        if (!o || o == t || at<P>(o, V::parent) || !at<P>(o, V::cur) || !isRail(at<P>(o, V::cur))) continue;
        Vec &on = vec(o, V::nodes), &of = vec(o, V::frags);
        for (int q = std::max(1, at<int>(o, V::idx)); q < of.size() && q + 1 < on.size(); q++) {
            auto it = ours.find(of[q]);
            if (it != ours.end() && on[q] != it->second) return o;
        }
    }
    // A train in the platform we go to has no new route yet, but it may want to come out this way.
    const float need = trainLength(t) + STOP_GAP;
    float run = 0;
    bool passedSwitch = false;
    for (int j = p.endNode; j < f.size() && j + 1 < n.size() && j - p.endNode < MAX_PIECES; j++) {
        if (junction(n[j])) { passedSwitch = true; run = 0; }
        if (f[j]) run += at<float>(f[j], F::length);
        if (j + 2 < n.size() && n[j + 2] == n[j]) return nullptr;
        P s = signalAt(n[j + 1]);
        if (!s || !facing(s, n[j + 1], n[j])) continue;
        if (passedSwitch ? run >= need : at<int>(s, S::type) != 0) return nullptr;
    }
    P station = platformAt(n[n.size() - 1]);
    if (!station) return nullptr;
    Vec &v = vec(station, F::vehicles);
    for (int k = 0; k < v.size(); k++) if (v[k] && headOf(v[k]) != t) return headOf(v[k]);
    for (auto &r : res) if (r.train != t && r.platform == station && alive(r.train) && holdsPlatform(r)) return r.train;
    return nullptr;
}

bool Engine::mayPass(P t) {
    if (at<char>(t, V::ignoreRed)) return true;
    Vec &n = vec(t, V::nodes);
    const int i = at<int>(t, V::idx);
    P cur = at<P>(t, V::cur);
    auto pass = [&]() { at<float>(t, V::rerouteTimer) = 0; return true; };
    if (i < 1 || i >= n.size() || !cur || at<P>(t, V::working)) return pass();
    if (i + 1 < n.size() && n[i - 1] == n[i + 1]) return pass(); // turns round here, does not enter the next piece

    if (Reservation *r = find(t)) {
        int from;
        if (reservedAhead(*r, from) || holdsPlatform(*r)) return pass();
    }
    P s = signalAt(n[i]);
    const bool atSignal = s && facing(s, n[i], n[i - 1]);
    const bool departing = at<int>(cur, F::nettype) == 2;
    const bool near = at<float>(cur, F::length) - at<float>(t, V::dist) <= LOOK;
    if (!near && (atSignal || departing || (frame + at<int>(t, 4)) % 16)) return pass();

    if (warmup > 0) return !near; // right after loading, the game has not put all trains on their tracks yet

    auto w = waits.find(t);
    if (w != waits.end() && near && w->second.atEnd) {
        if (w->second.frame == frame) return false; // asked again in the same frame
        if ((frame + at<int>(t, 4)) % 8) {          // a waiting train looks again every 8th frame
            w->second.frame = frame;
            w->second.gs += gs;
            at<float>(t, V::rerouteTimer) -= gs;
            return false;
        }
    }

    int why = FREE, nearWhy = FREE;
    Plan p = plan(t, i, false);
    if (p.frags.empty() && !p.platform) return pass(); // already at the end of its way
    P blocker = conflict(t, p, why, !atSignal && !departing);
    // On single track a signal is a waiting place only if others can get past. If not, go on to the next one.
    for (P o; !blocker && (o = oncoming(t, p)) && !canBePassed(t, p);) {
        p = plan(t, i, false, p.endNode);
        blocker = conflict(t, p, why, !atSignal && !departing);
        if (blocker) why = ONCOMING;
    }
    if (blocker && !atSignal && !departing && p.anySignal) {
        // Between signals, for example right after loading a save: the way to the next signal is enough.
        Plan q = plan(t, i, true);
        if (!conflict(t, q, nearWhy, true)) { p = q; blocker = nullptr; }
    }
    if (!blocker) {
        drop(t);
        res.push_back({t, p.frags, p.to, p.platform});
        waits.erase(t);
        stats.granted++;
        if (onGrant) onGrant(t, p.frags, atSignal, departing);
        at<P>(t, V::waitsFor) = nullptr;
        if (hooks.reservePlatform) hooks.reservePlatform(t);
        at<P>(t, V::waitsFor) = nullptr;
        return pass();
    }
    if (!atSignal && !p.anySignal) { stats.freeRun++; return pass(); } // line without signals: the game's own rules

    Wait &q = waits[t];
    q.frame = frame;
    q.atEnd = near;
    if (near) q.gs += gs;
    if (!near) return true;
    if (!atSignal && !departing && q.gs > PATIENCE && nearWhy != OCCUPIED) {
        if (!q.gaveUp) { q.gaveUp = true; stats.gaveUp++; if (onGaveUp) onGaveUp(t, blocker, why); }
        return pass();
    }
    if (q.why != why) { q.why = why; stats.refused[why]++; }
    if (q.gs > 400 && !q.reported) { q.reported = true; if (onLongWait) onLongWait(t, blocker, why); }

    at<P>(t, V::waitsFor) = blocker;
    if (P pf = at<P>(t, V::platform)) { at<P>(pf, F::platformOwner) = nullptr; at<P>(t, V::platform) = nullptr; }
    for (int k = i; k < i + 3 && k + 1 < n.size(); k++) if (k > 0 && n[k - 1] == n[k + 1]) return false;
    float &timer = at<float>(t, V::rerouteTimer);
    timer -= gs;
    if (timer <= 0) {
        if (hooks.calcRoute) hooks.calcRoute(t);
        at<char>(t, V::needRoute) = 0;
        at<float>(t, V::rerouteTimer) = REROUTE;
    }
    return false;
}

void Engine::lamps(Vec &signals) {
    for (int i = 0; i < signals.size(); i++) {
        P s = signals[i];
        if (!s) continue;
        int t = at<int>(s, S::type);
        if (t < 0 || t > 2) continue;
        unsigned char m = at<unsigned char>(s, S::mode);
        bool path = isPathSignal(s); // its back side is always open
        at<unsigned char>(s, LAMP_A) = path && m == 3 ? 2 : 0;
        at<unsigned char>(s, LAMP_B) = path && m == 2 ? 2 : 0;
    }
    for (auto &r : res) {
        if (!alive(r.train)) continue;
        int from, k = reservedAhead(r, from);
        Vec &n = vec(r.train, V::nodes);
        for (int q = from; q < from + k && q < n.size(); q++) {
            P s = signalAt(n[q]);
            if (!s || q < 1) continue;
            Vec &nb = vec(n[q], H::neighbours);
            if (nb.size() < 2) continue;
            at<unsigned char>(s, nb[1] == n[q - 1] ? LAMP_B : LAMP_A) = 2;
        }
    }
}

} // namespace ss
