// SovietSignals.dll: connects the signal engine to Workers & Resources: Soviet Republic.
#include "hook.h"
#include "engine.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <shlwapi.h>

#define VERSION "0.1.3"
using ss::P; using ss::Vec; using ss::at;

static const DWORD GAME_BUILD = 0x6B05A574;  // Steam build 26953348

static ss::Engine engine;
static CRITICAL_SECTION lock;
static FILE *logFile;
static bool overlay;
static int overlayKey = VK_F8;
struct Guard { Guard() { EnterCriticalSection(&lock); } ~Guard() { LeaveCriticalSection(&lock); } };

static void say(const char *fmt, ...) {
    if (!logFile) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(logFile, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, fmt); vfprintf(logFile, fmt, a); va_end(a);
    fputc('\n', logFile); fflush(logFile);
}

// Full path of a file next to this DLL: the game's folder, or the Workshop folder when TesmioLoader found us there.
static const char *beside(const char *file) {
    static char p[MAX_PATH + 100];
    HMODULE me = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const char *)&beside, &me);
    DWORD n = GetModuleFileNameA(me, p, MAX_PATH);
    while (n && p[n - 1] != '\\' && p[n - 1] != '/') n--;
    lstrcpynA(p + n, file, (int)(sizeof p - n));
    return p;
}

// ---- the game ---------------------------------------------------------------------
static P const game = (P)0x140a1ef20_g;
static Vec *const vehicles = (Vec *)0x140a317e8_g;
static Vec &signals() { return ss::vec(game, 0x10318); }
static void *const timer = (void *)0x140a1eef0_g;
static void *const trackColours = (void *)0x140a31dc8_g;
typedef char (*MayPassFn)(P);
typedef void (*CalcRouteFn)(P, char, int, void *, char, char);
typedef void (*CreateFn)(P, P, char, char, char);
typedef void (*ChangeFn)(P, P, char, char);
typedef char (*ButtonFn)(P, P, void *, float, float, float, int, char, char);
typedef wchar_t *(*TextFn)(void *, int);
static MayPassFn mayPassOrig;
static CreateFn createOrig;
static ChangeFn changeOrig;
static ButtonFn buttonOrig;
static TextFn textOrig;
static float (*powerTime)(void *, float, bool, bool);
static const auto isMetro = (char (*)(P))0x1406f1620_g;
static const auto calcRoute = (CalcRouteFn)0x1406b33c0_g;
static const auto reservePlatform = (char (*)(P))0x1406e5eb0_g;
static const auto findTool = (P (*)(P, const char *))0x14003d8d0_g;
static const auto addColour = (void (*)(void *, void *))0x14046c680_g;

static const char *tool() { P t = at<P>(game, 0xd4c8); return t ? (const char *)t : ""; }
static bool inTutorial() { return at<int>(game, 0x13230) != -1; }

static char onMayPass(P train) {
    if (isMetro(train)) return mayPassOrig(train); // metro keeps the game's close headway
    Guard g;
    return engine.mayPass(train);
}
static void onFrame(void *) {
    Guard g;
    engine.newFrame(powerTime(timer, 0.001f, false, false));
}
static void onDrawSignals(void *) { Guard g; engine.lamps(signals()); }
static void onLoad(void *) { Guard g; engine.clear(); }

static void onUi(void *) {
    static bool was;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    bool down = overlayKey && pid == GetCurrentProcessId() && (GetAsyncKeyState(overlayKey) & 0x8000);
    if (down && !was) overlay = !overlay;
    was = down;
    if (!overlay || at<int>(game, 0x14) >= 0) return;
    Guard g;
    static const int palette[2] = {0, 3}; // the game's own highlight colours: green, orange
    int count = vehicles->size();
    for (auto &r : engine.res) {
        bool live = false;
        for (int i = 0; i < count && !live; i++) live = (*vehicles)[i] == r.train;
        if (!live) continue;
        int from, k = engine.reservedAhead(r, from);
        const int kind = palette[(unsigned)at<int>(r.train, 4) % 2];
        for (int q = from; q < from + k; q++) {
            P f = ss::vec(r.train, 0x6b8)[q];
            if (!f) continue;
            struct { P f; int kind; float rgba[4]; int pad; } e = {f, kind, {}, 0};
            addColour(trackColours, &e);
        }
    }
}

// A new signal from the first button is one-way right away; the game would make it two-way.
static void onCreate(P g, P hub, char chain, char waypoint, char mixed) {
    createOrig(g, hub, chain, waypoint, mixed);
    P s = at<P>(hub, 0xb8);
    if (s && !chain && !waypoint && !mixed && !inTutorial() && !strcmp(tool(), "rail_semaphore") && at<int>(hub, 0xe0) == 1) at<int>(s, 0x14) = 1;
}
// Clicking again only turns it round, it never becomes two-way.
static void onChange(P g, P hub, char chain, char mixed) {
    changeOrig(g, hub, chain, mixed);
    P s = at<P>(hub, 0xb8);
    if (s && !inTutorial() && at<int>(hub, 0xe0) == 1 && at<int>(s, 0x14) == 0 && !at<char>(s, 0x1aa) && !strcmp(tool(), "rail_semaphore")) at<int>(s, 0x14) = 1;
}
// Own button pictures, if the files are there. Same two calls the game uses to load a button picture.
static void useIcon(P item) {
    static const char *const icons[][2] = {{"rail_semaphore", "oneway"}, {"rail_semaphore_mixedchain", "path"}, {"rail_semaphore_double", "double"}};
    static bool done[3];
    typedef void *(*NewTexture)(void *, const char *);
    static const auto newTexture = (NewTexture)GetProcAddress(GetModuleHandleA("C3DDLL64.dll"), "?CreateManagedTexture@C3D_MIDDLEPOINT@@QEAAPEAVC3DAPI_TEXTURE@@PEBD@Z");
    for (int i = 0; i < 3; i++) {
        if (done[i] || strcmp((const char *)item, icons[i][0])) continue;
        done[i] = true;
        char file[80], media[MAX_PATH], name[MAX_PATH]; snprintf(file, sizeof file, "media_soviet\\editor\\soviet_signals_%s.png", icons[i][1]);
        const char *full = beside(file);
        // The game looks for pictures from its media_soviet folder on, so the name leads from there to our file.
        if (!newTexture || GetFileAttributesA(full) == INVALID_FILE_ATTRIBUTES || !GetFullPathNameA("media_soviet", sizeof media, media, nullptr)) continue;
        if (!PathRelativePathToA(name, media, FILE_ATTRIBUTE_DIRECTORY, full, FILE_ATTRIBUTE_NORMAL)) { say("no way to picture %s", full); continue; }
        for (char *c = name; *c; c++) if (*c == '\\') *c = '/';
        say("picture %s", name);
        void *t = newTexture((void *)0x140a34d90_g, name);
        if (!t) continue;
        (*(void (***)(void *, const char *, int, int, int, int))t)[2](t, name, 0, 0, 0, 0);
        at<void *>(item, 0x58) = t;
    }
}
// Railway menu row: one-way, path, double, remove. No block and chain signals.
static char onButton(P g, P item, void *out, float x, float y, float scale, int a, char b, char c) {
    uintptr_t from = (uintptr_t)__builtin_return_address(0);
    const bool oldMenu = from > 0x1403b4ce0_g && from < 0x1403b4ce0_g + 0xd7cf; // has five signal buttons, the new one four
    const bool newMenu = from > 0x140094020_g && from < 0x140094020_g + 0x84dc;
    if (item && (oldMenu || newMenu) && !inTutorial()) {
        const char *n = (const char *)item, *use = nullptr;
        if (!strcmp(n, "rail_semaphore_chain")) use = "rail_semaphore_mixedchain";
        else if (!strcmp(n, "rail_semaphore_mixedchain")) use = "rail_semaphore_double";
        else if (oldMenu && !strcmp(n, "rail_semaphore_double")) use = "rail_semaphorecancel";
        else if (oldMenu && !strcmp(n, "rail_semaphorecancel")) return 0;
        if (use) if (P other = findTool(g, use)) item = other;
        useIcon(item);
    }
    return buttonOrig(g, item, out, x, y, scale, a, b, c);
}

static wchar_t *onText(void *self, int id) {
    switch (id) {
    case 1034: return (wchar_t *)L"One-way path signal\r\nTrains pass in one direction only. Click it again to turn it round.";
    case 1035: return (wchar_t *)L"Remove signal";
    case 20015: return (wchar_t *)L"Path signal\r\nTrains from behind pass freely. Click it again to turn it round.";
    case 20124: return (wchar_t *)L"Double one-way path signals";
    case 19034: return (wchar_t *)L"Click the signal again to turn it round.";
    case 19517: return (wchar_t *)
        L"This game runs with the Soviet Signals mod. There are two signals:\n\n"
        L"One-way path signal: trains pass in one direction only. Use it on double track and in front of junctions.\n\n"
        L"Path signal: controls trains from the front, trains from behind pass freely. Use it at platforms and passing loops.\n\n"
        L"A train reserves its whole way to the next signal where it can stand without blocking others, then the lamp turns green. "
        L"Several trains can use one junction at once if their ways do not touch.\n\n"
        L"Put signals where a train may wait: in front of junctions, not in the middle of them. On single track, put them only at the passing loops. "
        L"F8 shows the reserved track.";
    }
    return textOrig(self, id);
}

static void longWait(P train, P blocker, int why) {
    static const char *names[] = {"free", "track occupied", "track reserved", "switch in use", "oncoming train"};
    say("train %d has waited 400 game seconds: %s by train %d", at<int>(train, 4), names[why], at<int>(blocker, 4));
}
static void gaveUp(P train, P blocker, int why) {
    static const char *names[] = {"free", "track occupied", "track reserved", "switch in use", "oncoming train"};
    say("train %d between two signals drives on without a reservation: %s by train %d", at<int>(train, 4), names[why], at<int>(blocker, 4));
}
static void statsLine() {
    auto &s = engine.stats;
    say("granted %llu, held: occupied %llu reserved %llu switch %llu oncoming %llu, gave up %llu, no signals %llu, waiting now %zu, reservations %zu",
        s.granted, s.refused[1], s.refused[2], s.refused[3], s.refused[4], s.gaveUp, s.freeRun, engine.waits.size(), engine.res.size());
}
#ifdef SS_LAB
#include "lab.inc"
#define UI_HOOK labUi
#else
#define UI_HOOK onUi
#endif

static Hook hooks[] = {
    {"may pass", 0x1406e0630_g, "40 53 48 83 ec 70 80 b9 e0 05 00 00 00 48 8b d9", (void *)onMayPass, false, (void **)&mayPassOrig},
    {"frame", 0x14041de40_g, "40 55 57 41 57 48 8d ac 24 90 fd ff ff 48 81 ec 70 03 00 00", (void *)onFrame, true, nullptr},
    {"load", 0x140455300_g, "40 55 41 54 41 55 41 56 41 57 48 8d ac 24 f0 33 ff ff", (void *)onLoad, true, nullptr},
    {"new game", 0x140453720_g, "48 8b c4 55 41 56 41 57 48 8d a8 98 fa ff ff", (void *)onLoad, true, nullptr},
    {"draw signals", 0x140439020_g, "40 55 41 54 41 55 41 56 41 57 48 8d ac 24 40 e1 ff ff", (void *)onDrawSignals, true, nullptr},
    {"ui", 0x14032b8c0_g, "40 55 41 54 41 55 41 56 41 57 48 8d ac 24 e0 db ff ff", (void *)UI_HOOK, true, nullptr},
#ifdef SS_LAB
    {"lab warnings", 0x1404f2970_g, "48 89 5c 24 10 48 89 6c 24 18 56 41 56 41 57", (void *)labWarning, true, nullptr},
#endif
    {"create", 0x14043d580_g, "48 8b c4 55 41 54 41 55 41 56 41 57 48 8b ec", (void *)onCreate, false, (void **)&createOrig},
    {"change", 0x14043e680_g, "48 89 5c 24 08 48 89 6c 24 10 48 89 74 24 18", (void *)onChange, false, (void **)&changeOrig},
    {"button", 0x1403a15a0_g, "48 8b c4 48 89 58 18 55 56 57 41 54 41 55 41 56", (void *)onButton, false, (void **)&buttonOrig},
};
// The lamp code reads our two bytes instead of the block state.
static const struct { uintptr_t addr; unsigned char from[4], to; } lampPatches[] = {
    {0x14043acf7_g, {0x41, 0x80, 0xbe, 0xa8}, 0xae}, {0x14043ad16_g, {0x41, 0x38, 0xbe, 0xab}, 0xae}, {0x14043ad2c_g, {0x41, 0x80, 0xbe, 0xab}, 0xae},
    {0x14043b391_g, {0x41, 0x80, 0xbe, 0xa9}, 0xaf}, {0x14043b3af_g, {0x41, 0x38, 0xbe, 0xac}, 0xaf}, {0x14043b3c5_g, {0x41, 0x80, 0xbe, 0xac}, 0xaf},
};

static int off(const char *why) {
    say("mod is OFF: %s", why);
    char m[400]; snprintf(m, sizeof m, "Soviet Signals is switched off for this run:\n%s\n\nThe game starts without it. Your saves are not affected.", why);
    MessageBoxA(nullptr, m, "Soviet Signals " VERSION, MB_ICONWARNING | MB_SETFOREGROUND);
    return 1;
}
static int hookGame() {
    powerTime = (float (*)(void *, float, bool, bool))GetProcAddress(GetModuleHandleA("C3DDLL64.dll"), "?PowerTime@C3D_TIMER@@QEAAMM_N0@Z");
    if (!powerTime) return off("the game's timer was not found.");
    for (auto &h : hooks) if (!hookCheck(h)) { say("unexpected code at %s", h.name); return off("another mod changed the same game code in a way this mod does not know."); }
    for (auto &l : lampPatches) if (memcmp((void *)l.addr, l.from, 4)) return off("the lamp code looks different than expected.");

    engine.vehicles = vehicles;
    engine.onLongWait = longWait;
    engine.onGaveUp = gaveUp;
    engine.hooks.reservePlatform = [](P t) { reservePlatform(t); };
    engine.hooks.calcRoute = [](P t) { auto rnd = *(int (**)())0x1408b30e8_g; calcRoute(t, 1, -1, nullptr, 1, (rnd() & 1) == 0); };

#ifdef SS_LAB
    engine.onGrant = labGrant;
#endif
    unsigned char *page = (unsigned char *)VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!page) return off("no memory for the hooks.");
#ifdef SS_LAB
    if (getenv("SS_OFF")) { for (auto &h : hooks) if (!strcmp(h.name, "ui") || !strncmp(h.name, "lab", 3)) hookInstall(h, page); say("lab: game's own signals"); return 0; }
#endif
    for (auto &h : hooks) say("hook %s: %s%s", h.name, hookInstall(h, page) ? "ok" : "FAILED", h.chained ? " (after another mod)" : "");
    for (auto &l : lampPatches) writeCode(l.addr + 3, &l.to, 1);
    auto *slot = (TextFn *)0x1408b1930_g;
    textOrig = *slot;
    TextFn mine = onText;
    writeCode((uintptr_t)slot, &mine, 8);

    const char *ini = beside("SovietSignals.ini");
    overlayKey = GetPrivateProfileIntA("SovietSignals", "OverlayKey", VK_F8, ini);
    overlay = GetPrivateProfileIntA("SovietSignals", "ShowReserved", 0, ini);
    say("ready");
    return 0;
}
static int start(bool wait) {
    static bool started;
    if (started) return 0;
    started = true;
    // A second copy (one in the game's folder, one from the Workshop) must not hook the game again.
    char once[60]; snprintf(once, sizeof once, "SovietSignals-%lu", GetCurrentProcessId());
    CreateMutexA(nullptr, FALSE, once);
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 1;
    InitializeCriticalSection(&lock);
    logFile = fopen("SovietSignals.log", "w");
    say("Soviet Signals " VERSION ", game at %llx", (unsigned long long)GetModuleHandleW(nullptr));
    HMODULE exe = GetModuleHandleW(nullptr);
    auto *dos = (IMAGE_DOS_HEADER *)exe;
    auto *nt = (IMAGE_NT_HEADERS64 *)((char *)exe + dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != GAME_BUILD) return off("this game version is not supported yet. Look for a newer version of the mod.");
    if (wait && atGameStart(0x1409ddbf8_g, 0x14089172c_g, [] { hookGame(); })) { say("waiting for the other plugins"); return 0; }
    return hookGame();
}
extern "C" __declspec(dllexport) int Mod_Start(void) { return start(false); }
// Both launchers finish every plugin's Init before calling Start. Move Node needs
// the original tool dispatcher during Init, even if we are first in the list.
extern "C" __declspec(dllexport) unsigned TsmPluginApiVersion(void) { return 3; } // the oldest it takes; we use nothing from it
extern "C" __declspec(dllexport) int TsmPluginInit(const void *, const char **info) { // info: name, version
    info[0] = "SovietSignals"; info[1] = VERSION;
    return 0;
}
extern "C" __declspec(dllexport) int TsmPluginStart(void) {
    return start(true);
}
BOOL WINAPI DllMain(HINSTANCE, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_DETACH && logFile && engine.stats.granted) statsLine();
    return TRUE;
}
