// Test build only. Writes the state of every train to lab.csv once per SS_EVERY real seconds (from the
// main thread). SS_OFF=1 leaves the game's own signals on, to compare. SS_FAST=1 sets the fast game speed.
#include <map>
#include <math.h>
static double labClock;
static int labWarn[64];
static void labWarning(P, float *pos, int type, int) {
    if (type != 1 && type != 2) return;
    labWarn[type]++;
    P who = nullptr; float best = 1e9f;
    for (int i = 0; i < vehicles->size(); i++) {
        P t = (*vehicles)[i];
        if (!t || at<P>(t, 0x398) || !at<P>(t, 0x798)) continue;
        static auto getPos = (void (*)(void *, float *))GetProcAddress(GetModuleHandleA("C3DDLL64.dll"), "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ");
        float q[4]; getPos(t + 0xd98, q);
        float d = fabsf(q[0] - pos[0]) + fabsf(q[2] - pos[2]);
        if (d < best) best = d, who = t;
    }
    P w = who ? at<P>(who, 0xce8) : nullptr;
    say("warning type %d at %.0f %.0f train %d speed %.1f waits for %d", type, pos[0], pos[2], who ? at<int>(who, 4) : -1, who ? at<float>(who, 0xd44) : 0, w ? at<int>(w, 4) : -1);
}
static void labFrame() {
    static FILE *f; static ULONGLONG next; static int every;
    labClock += powerTime(timer, 0.001f, false, false);
    ULONGLONG now = GetTickCount64();
    if (now < next) return;
    if (!f) { f = fopen("lab.csv", "w"); every = getenv("SS_EVERY") ? atoi(getenv("SS_EVERY")) : 3; if (!f) return; }
    next = now + every * 1000;
    if (getenv("SS_FAST") && at<int>(game, 0x5cc) == 1) at<int>(game, 0x5cc) = 2;
    Guard g;
    int n = vehicles->size(), sig = signals().size();
    for (int i = 0; i < n; i++) {
        P t = (*vehicles)[i];
        if (!t || at<P>(t, 0x398)) continue;
        P fr = at<P>(t, 0x798);
        if (!fr || (at<int>(fr, 0x12c) != 1 && at<int>(fr, 0x12c) != 2)) continue;
        P w = at<P>(t, 0xce8);
        fprintf(f, "%.1f,%d,%p,%.1f,%.0f,%d,%d,%d,%d,%d\n", labClock, at<int>(t, 4), (void *)fr, at<float>(t, 0x7a4), at<float>(fr, 0x11c), at<int>(fr, 0x12c),
                w ? at<int>(w, 4) : -1, ss::vec(t, 0x6b8).size(), at<int>(t, 0x700), sig);
    }
    for (int i = 0; i < n; i++) {
        P t = (*vehicles)[i];
        if (!t || !at<P>(t, 0x798) || !at<P>(t, 0x1748)) continue;
        P fr = at<P>(t, 0x798);
        if (at<int>(fr, 0x12c) != 1 && at<int>(fr, 0x12c) != 2) continue;
        Vec &on = ss::vec(fr, 0x38); bool in = false;
        for (int k = 0; k < on.size(); k++) in |= on[k] == t;
        P h = at<P>(t, 0x398);
        if (!in) say("not on its track list: %d of %d, track type %d, on list %d, own list %d, working %p", at<int>(t, 4), h ? at<int>(h, 4) : -1, at<int>(fr, 0x12c), on.size(), ss::vec(t, 0x7b8).size(), at<void *>(t, 0x528));
    }
    fflush(f);
    if (!getenv("SS_OFF")) statsLine();
}
// focus.txt with a train number: the camera jumps to the next signal on its way.
static void labFocus() {
    static int tick;
    if (++tick % 10) return;
    FILE *f = fopen("../run/focus.txt", "r");
    if (!f) return;
    int id = -1; fscanf(f, "%d", &id); fclose(f); remove("../run/focus.txt");
    for (int i = 0; i < vehicles->size(); i++) {
        P t = (*vehicles)[i];
        if (!t || at<int>(t, 4) != id) continue;
        Vec &n = ss::vec(t, 0x6a0);
        for (int k = at<int>(t, 0x700); k > 0 && k < n.size(); k++)
            if (n[k] && at<P>(n[k], 0xb8)) { ((void (*)(P, P, int))0x1403f67a0_g)(game, n[k], 3); return; }
    }
}
static void labGrant(P t, const std::vector<P> &fr, bool sig, bool dep) {
    char b[600]; int n = 0;
    for (P f : fr) {
        if (!f || n > 500) continue;
        n += snprintf(b + n, 60, " %05x", (unsigned)((uintptr_t)f >> 4 & 0xfffff));
        for (int i = 0; i < vehicles->size(); i++) { P o = (*vehicles)[i]; if (o && o != t && !at<P>(o, 0x398) && at<P>(o, 0x798) == f) n += snprintf(b + n, 60, "(!%d)", at<int>(o, 4)); }
    }
    say("grant %d idx %d/%d signal %d platform %d:%s", at<int>(t, 4), at<int>(t, 0x700), ss::vec(t, 0x6a0).size(), sig, dep, b);
}
static void labUi(void *a) { labFrame(); labFocus(); if (!getenv("SS_OFF")) onUi(a); }
