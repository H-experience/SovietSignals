// xinput9_1_0.dll: starts the DLLs listed in mods.txt, then behaves like the Windows one.
// Reads the same mods.txt and calls the same exports as the RepublicMP loader, so either loader works.
#include "hook.h"
#include <stdio.h>

static HMODULE real;
static FARPROC realFn(const char *n) {
    if (!real) {
        wchar_t p[MAX_PATH]; UINT k = GetSystemDirectoryW(p, MAX_PATH - 20);
        lstrcpyW(p + k, L"\\xinput9_1_0.dll");
        real = LoadLibraryW(p);
    }
    return real ? GetProcAddress(real, n) : nullptr;
}
#define FORWARD(name, args, call)                                                             \
    extern "C" __declspec(dllexport) DWORD WINAPI name args {                                  \
        static auto f = (DWORD(WINAPI *) args)realFn(#name);                                   \
        return f ? f call : ERROR_DEVICE_NOT_CONNECTED;                                        \
    }
FORWARD(XInputGetState, (DWORD i, void *s), (i, s))
FORWARD(XInputSetState, (DWORD i, void *v), (i, v))
FORWARD(XInputGetCapabilities, (DWORD i, DWORD f_, void *c), (i, f_, c))
FORWARD(XInputGetDSoundAudioDeviceGuids, (DWORD i, void *a, void *b), (i, a, b))

static unsigned char saved[14];
static uintptr_t entry;

static void startMods() {
    FILE *f = fopen("mods.txt", "r");
    if (!f) return;
    char line[260];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        size_t n = strlen(line);
        while (n && (line[n - 1] == ' ' || line[n - 1] == '\t')) line[--n] = 0;
        if (!n || line[0] == '#' || strpbrk(line, "/\\:")) continue; // plain file names only
        if (n < 5 || lstrcmpiA(line + n - 4, ".dll")) continue;
        HMODULE m = LoadLibraryA(line);
        if (!m) continue;
        auto go = (int (*)())GetProcAddress(m, "Mod_Start");
        if (!go) go = (int (*)())GetProcAddress(m, "RepublicMP_Start");
        if (go) go();
    }
    fclose(f);
}
static int atEntry() { // the game's entry point lands here once
    writeCode(entry, saved, sizeof saved);
    startMods();
    return ((int (*)())entry)();
}
BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    char *exe = (char *)GetModuleHandleW(nullptr);
    auto *nt = (IMAGE_NT_HEADERS64 *)(exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH);
    const wchar_t *name = wcsrchr(p, L'\\');
    if (!name || lstrcmpiW(name + 1, L"SOVIET64.exe")) return TRUE;
    entry = (uintptr_t)exe + nt->OptionalHeader.AddressOfEntryPoint;
    memcpy(saved, (void *)entry, sizeof saved);
    unsigned char j[14]; absJump(j, (void *)atEntry);
    writeCode(entry, j, sizeof j);
    return TRUE;
}
