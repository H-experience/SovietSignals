// Minimal inline hooks for x64. Every hook states the bytes it expects, nothing is written on a mismatch.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>

// Windows loads the game at a random address. Addresses in this source are the ones in the file (0x140000000 up),
// the _g behind them adds the distance to where the game really is.
static const uintptr_t SLIDE = (uintptr_t)GetModuleHandleW(nullptr) - 0x140000000;
inline uintptr_t operator""_g(unsigned long long a) { return (uintptr_t)a + SLIDE; }

struct Hook {
    const char *name;
    uintptr_t addr;
    const char *expect; // hex of the whole instructions that get moved, at least 14 bytes
    void *target;       // our function, or the callback of a "before" hook
    bool before;        // true: run target(first argument), then the original with all arguments intact
    void **original;    // filled with a callable original
    unsigned char bytes[32];
    int len;
    bool chained;       // another mod was here first
};

inline int hexBytes(const char *h, unsigned char *out) {
    int n = 0;
    for (; h[0] && h[1]; h += h[2] == ' ' ? 3 : 2) {
        auto v = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
        out[n++] = (unsigned char)(v(h[0]) * 16 + v(h[1]));
        if (!h[2]) break;
    }
    return n;
}

inline unsigned char *absJump(unsigned char *p, const void *to) {
    static const unsigned char j[6] = {0xff, 0x25, 0, 0, 0, 0};
    memcpy(p, j, 6); memcpy(p + 6, &to, 8);
    return p + 14;
}

inline bool hookCheck(Hook &h) {
    h.len = hexBytes(h.expect, h.bytes);
    const unsigned char *p = (const unsigned char *)h.addr;
    h.chained = p[0] == 0xe9 || (p[0] == 0xff && p[1] == 0x25);
    return h.len >= 14 && (h.chained || !memcmp(p, h.bytes, h.len));
}

inline bool writeCode(uintptr_t addr, const void *src, size_t n) {
    DWORD old;
    if (!VirtualProtect((void *)addr, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void *)addr, src, n);
    VirtualProtect((void *)addr, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)addr, n);
    return true;
}

inline bool hookInstall(Hook &h, unsigned char *&page) {
    unsigned char *const orig = page;
    const unsigned char *p = (const unsigned char *)h.addr;
    int patch = 14;
    if (h.chained) { // call the other mod's hook as our "original"
        const void *to;
        if (p[0] == 0xe9) { int32_t d; memcpy(&d, p + 1, 4); to = p + 5 + d; }
        else { int32_t d; memcpy(&d, p + 2, 4); memcpy(&to, p + 6 + d, 8); }
        page = absJump(page, to);
    } else {
        memcpy(page, p, h.len);
        page = absJump(page + h.len, p + h.len);
    }
    page = (unsigned char *)(((uintptr_t)page + 15) & ~15ull);
    if (h.original) *h.original = orig;
    const void *entry = h.target;
    if (h.before) {
        unsigned char *t = page;
        entry = t;
        static const unsigned char save[] = {
            0x48, 0x81, 0xec, 0x88, 0, 0, 0,                                             // sub rsp,88h
            0x48, 0x89, 0x4c, 0x24, 0x20, 0x48, 0x89, 0x54, 0x24, 0x28,                  // rcx, rdx
            0x4c, 0x89, 0x44, 0x24, 0x30, 0x4c, 0x89, 0x4c, 0x24, 0x38,                  // r8, r9
            0x0f, 0x29, 0x44, 0x24, 0x40, 0x0f, 0x29, 0x4c, 0x24, 0x50,                  // xmm0, xmm1
            0x0f, 0x29, 0x54, 0x24, 0x60, 0x0f, 0x29, 0x5c, 0x24, 0x70, 0x48, 0xb8};     // xmm2, xmm3, mov rax,
        static const unsigned char load[] = {
            0xff, 0xd0, 0x48, 0x8b, 0x4c, 0x24, 0x20, 0x48, 0x8b, 0x54, 0x24, 0x28,      // call rax
            0x4c, 0x8b, 0x44, 0x24, 0x30, 0x4c, 0x8b, 0x4c, 0x24, 0x38,
            0x0f, 0x28, 0x44, 0x24, 0x40, 0x0f, 0x28, 0x4c, 0x24, 0x50,
            0x0f, 0x28, 0x54, 0x24, 0x60, 0x0f, 0x28, 0x5c, 0x24, 0x70,
            0x48, 0x81, 0xc4, 0x88, 0, 0, 0};
        memcpy(t, save, sizeof save); t += sizeof save;
        memcpy(t, &h.target, 8); t += 8;
        memcpy(t, load, sizeof load); t += sizeof load;
        t = absJump(t, orig);
        page = (unsigned char *)(((uintptr_t)t + 15) & ~15ull);
    }
    unsigned char j[14];
    absJump(j, entry);
    return writeCode(h.addr, j, patch);
}

// Runs fn after TesmioLoader has started every plugin and before the first line of the game.
// Plugins compare the game's code with what they know before they touch it, and give up if we were there first.
// main: the C runtime's main function. Every way into the game passes it, also when a loader works from the entry point.
// startupState: the C runtime's, 0 until main has run. False: the game is already running, nothing was done.
static unsigned char mainSaved[14];
static uintptr_t mainAt;
static void (*mainFn)();
inline int mainReached() {
    writeCode(mainAt, mainSaved, sizeof mainSaved);
    mainFn();
    return ((int (*)())mainAt)(); // the game, or the next mod that waits here
}
inline bool atGameStart(uintptr_t startupState, uintptr_t main, void (*fn)()) {
    if (*(volatile int *)startupState) return false;
    mainAt = main; mainFn = fn;
    memcpy(mainSaved, (void *)main, sizeof mainSaved);
    unsigned char j[14]; absJump(j, (void *)mainReached);
    return writeCode(main, j, sizeof j);
}
