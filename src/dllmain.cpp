// Nioh 3 Cancel Mod - dinput8.dll proxy.
//
// Drop next to Nioh3.exe. The game imports DirectInput8Create, so Windows
// loads this dll; every dinput8 export is forwarded to the real system copy.
// A worker thread waits until the game's code section is readable (the exe
// is decrypted in memory at startup), finds the two cancel gates by
// signature, and redirects each to a small stub in stubs.asm:
//   site -> E9 jmp -> 14-byte thunk in a nearby page -> stub -> back.
// If the signatures are missing or ambiguous, nothing is patched.
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cwchar>
#include "scanner.h"

#define CANCEL_MOD_VERSION "2.2"

// ---- shared with stubs.asm ----
extern "C" {
    __declspec(dllexport) HRESULT WINAPI DirectInput8Create(
        HINSTANCE hinst, DWORD dwVersion, REFIID riid, LPVOID* ppvOut, LPVOID punkOuter);
    void cancel_gate1_stub();
    void cancel_gate2_rbp();
    void cancel_gate2_r14();

    // flags (cancel.ini)
    uint8_t  g_flags_armed = 0;       // master switch, toggled by the hotkey
    uint8_t  g_flag_dodge = 1;
    uint8_t  g_flag_block = 0;
    uint8_t  g_flag_mist  = 1;
    uint8_t  g_flag_g2    = 0;        // gate 2 override (on when block or mist is on)

    // fire counters, written to the log every 10 s when debug=1
    volatile uint32_t g_cnt_dodge = 0, g_cnt_block = 0, g_cnt_mist = 0, g_cnt_g2 = 0;

    // stub return targets, set before the patches go live
    uint64_t g_back1 = 0;
    uint64_t g_back2_fall = 0;
    uint64_t g_back2_branch = 0;
}

static HMODULE g_self;
static WCHAR   g_dir[MAX_PATH];
static WCHAR   g_logDir[MAX_PATH];   // dll folder, or %TEMP% if that is read-only
static bool    g_logDirResolved = false;

// ---------------------------------------------------------------- logging --
static void ResolveLogDir() {
    g_logDirResolved = true;
    wcscpy_s(g_logDir, g_dir);
    WCHAR path[MAX_PATH];
    std::swprintf(path, MAX_PATH, L"%s\\cancel_mod.log", g_dir);
    HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); return; }
    WCHAR tmp[MAX_PATH];
    if (GetTempPathW(MAX_PATH, tmp)) { wcscpy_s(g_logDir, tmp); return; }
}

static void Log(const char* fmt, ...) {
    if (!g_logDirResolved) ResolveLogDir();
    WCHAR path[MAX_PATH];
    std::swprintf(path, MAX_PATH, L"%s\\cancel_mod.log", g_logDir);
    HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st; GetLocalTime(&st);
    char line[512];
    int n = std::snprintf(line, sizeof line, "[%02u:%02u:%02u] ", st.wHour, st.wMinute, st.wSecond);
    va_list ap; va_start(ap, fmt);
    n += std::vsnprintf(line + n, sizeof line - n, fmt, ap);
    va_end(ap);
    if (n > 0 && n < (int)sizeof line - 2) { line[n++] = '\n'; WriteFile(h, line, n, nullptr, nullptr); }
    CloseHandle(h);
}

// ------------------------------------------------------- dinput8 proxy ----
static HMODULE RealDInput8() {
    static HMODULE h;
    if (!h) {
        // Load by absolute path: a bare "dinput8.dll" resolves to the module
        // already loaded under that name - this dll - and the forwarder would
        // call itself until the stack overflows.
        WCHAR sys[MAX_PATH];
        GetSystemDirectoryW(sys, MAX_PATH);
        wcscat_s(sys, L"\\dinput8.dll");
        h = LoadLibraryExW(sys, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        Log("proxy: real dinput8 = %p", (void*)h);
    }
    return h;
}

extern "C" __declspec(dllexport) HRESULT WINAPI DirectInput8Create(
    HINSTANCE hinst, DWORD dwVersion, REFIID riid, LPVOID* ppvOut, LPVOID punkOuter) {
    using Fn = decltype(&DirectInput8Create);
    auto fn = (Fn)GetProcAddress(RealDInput8(), "DirectInput8Create");
    if (!fn) return E_FAIL;
    return fn(hinst, dwVersion, riid, ppvOut, punkOuter);
}

#define FWD_STUB(name, ret) \
    extern "C" __declspec(dllexport) ret WINAPI name() { \
        auto fn = (ret (WINAPI*)())GetProcAddress(RealDInput8(), #name); \
        return fn ? fn() : (ret)0; \
    }
FWD_STUB(DllCanUnloadNow,   HRESULT)
FWD_STUB(DllGetClassObject, HRESULT)
FWD_STUB(DllRegisterServer, HRESULT)
FWD_STUB(DllUnregisterServer, HRESULT)

// ------------------------------------------------------------ installer ---
static bool GetTextSection(uintptr_t base, const uint8_t** outPtr, size_t* outSize) {
    auto* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = (IMAGE_NT_HEADERS64*)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (memcmp(sec[i].Name, ".text", 5) == 0) {
            *outPtr = (const uint8_t*)(base + sec[i].VirtualAddress);
            *outSize = sec[i].Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

static void* AllocCaveNear(uintptr_t nearAddr) {
    // one page within +-2 GB, so the 5-byte E9 jump at each gate can reach it
    for (uintptr_t addr = nearAddr - 0x1000; addr > nearAddr - 0x7F000000ULL; addr -= 0x1000) {
        void* p = VirtualAlloc((void*)addr, 0x1000, MEM_RESERVE | MEM_COMMIT,
                               PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    for (uintptr_t addr = nearAddr + 0x100000; addr < nearAddr + 0x7F000000ULL; addr += 0x1000) {
        void* p = VirtualAlloc((void*)addr, 0x1000, MEM_RESERVE | MEM_COMMIT,
                               PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return nullptr;
}

static void WriteThunk(uint8_t* cave, const void* target) {
    // FF 25 00000000  jmp qword ptr [rip+0], followed by the absolute target
    static const uint8_t kJmp[6] = {0xFF,0x25,0x00,0x00,0x00,0x00};
    memcpy(cave, kJmp, 6);
    memcpy(cave + 6, &target, 8);
}

static bool PatchSite(void* site, size_t len, const void* thunk) {
    uintptr_t s = (uintptr_t)site, t = (uintptr_t)thunk;
    int64_t rel = (int64_t)t - (int64_t)(s + 5);
    if (rel < INT32_MIN || rel > INT32_MAX) return false;
    uint8_t code[8] = {0xE9, 0,0,0,0, 0x90,0x90,0x90};
    memcpy(code + 1, &rel, 4);
    DWORD oldp;
    if (!VirtualProtect(site, len, PAGE_EXECUTE_READWRITE, &oldp)) return false;
    memcpy(site, code, len);
    VirtualProtect(site, len, oldp, &oldp);
    FlushInstructionCache(GetCurrentProcess(), site, len);
    return true;
}

static void Install(const uint8_t* text, cancelmod::GateSites g) {
    uint8_t* gate1 = (uint8_t*)text + g.gate1;
    uint8_t* gate2 = (uint8_t*)text + g.gate2;
    size_t  g2len  = (g.objReg == 0) ? 6 : 7;         // rbp: cmp 4 + jne 2, r14: cmp 5 + jne 2
    const void* stub2 = (g.objReg == 0) ? (void*)cancel_gate2_rbp : (void*)cancel_gate2_r14;

    if (gate1[0] != 0xFF || gate2[0] != ((g.objReg == 0) ? 0x80 : 0x41)) {
        Log("install aborted: unexpected bytes gate1=%02X gate2=%02X", gate1[0], gate2[0]);
        return;
    }

    void* cave = AllocCaveNear((uintptr_t)text);
    if (!cave) { Log("install failed: no free page within jump range"); return; }
    uint8_t* thunk1 = (uint8_t*)cave;
    uint8_t* thunk2 = thunk1 + 16;
    WriteThunk(thunk1, (void*)cancel_gate1_stub);
    WriteThunk(thunk2, stub2);

    // return targets before the patches go live
    g_back1        = (uint64_t)(gate1 + 6);
    g_back2_fall   = (uint64_t)(gate2 + g2len);
    g_back2_branch = (uint64_t)(gate2 + g2len + (int8_t)g.jneRel8);

    if (!PatchSite(gate1, 6, thunk1)) { Log("install failed: gate1 write"); return; }
    if (!PatchSite(gate2, g2len, thunk2)) { Log("install failed: gate2 write"); return; }

    if (gate1[0] != 0xE9 || gate2[0] != 0xE9) {
        Log("install verify failed: gate1=%02X gate2=%02X", gate1[0], gate2[0]);
        return;
    }

    Log("installed: gate1=%llX gate2=%llX (%s form)",
        (unsigned long long)gate1, (unsigned long long)gate2, g.objReg == 0 ? "rbp" : "r14");
    Log("hooks live (passthrough until armed): dodge=%d mist=%d block=%d",
        g_flag_dodge, g_flag_mist, g_flag_block);
}

// ---------------------------------------------------------------- worker --
// ANSI ini path beside the dll (GetPrivateProfileIntA takes LPCSTR)
static const char* IniPathA() {
    static char buf[MAX_PATH];
    if (!buf[0]) {
        WCHAR w[MAX_PATH]; char a[MAX_PATH];
        std::swprintf(w, MAX_PATH, L"%s\\cancel.ini", g_dir);
        WideCharToMultiByte(CP_ACP, 0, w, -1, a, MAX_PATH, nullptr, nullptr);
        strcpy_s(buf, a);
    }
    return buf;
}

static DWORD WINAPI Worker(LPVOID) {
    int timeoutSec = GetPrivateProfileIntA("cancel", "scan_timeout_sec", 120, IniPathA());
    int hotkeyVk   = GetPrivateProfileIntA("cancel", "hotkey_vk", 118, IniPathA());      // F7
    int startOn    = GetPrivateProfileIntA("cancel", "enabled_at_start", 0, IniPathA());
    int debugLog   = GetPrivateProfileIntA("cancel", "debug", 0, IniPathA());
    g_flag_dodge = (uint8_t)GetPrivateProfileIntA("cancel", "dodge", 1, IniPathA());
    g_flag_block = (uint8_t)GetPrivateProfileIntA("cancel", "block", 0, IniPathA());
    g_flag_mist  = (uint8_t)GetPrivateProfileIntA("cancel", "mist",  1, IniPathA());
    g_flags_armed = (uint8_t)(startOn || hotkeyVk == 0 ? 1 : 0);
    g_flag_g2 = (uint8_t)(g_flag_block || g_flag_mist ? 1 : 0);

    uintptr_t base = (uintptr_t)GetModuleHandleW(nullptr);
    Log("Nioh 3 Cancel Mod v" CANCEL_MOD_VERSION ": dodge=%d mist=%d block=%d armed=%d hotkey=VK_%d",
        g_flag_dodge, g_flag_mist, g_flag_block, g_flags_armed, hotkeyVk);

    const uint8_t* text; size_t size;
    if (!GetTextSection(base, &text, &size)) { Log("no .text section - not patching"); return 0; }

    // 1: wait until the game's code is decrypted and the gates appear
    cancelmod::GateSites g{};
    bool found = false;
    for (int t = 0; t < timeoutSec * 4; ++t) {
        g = cancelmod::ScanText(text, size);
        if (g.found) { found = true; break; }
        Sleep(250);
    }
    if (!found) { Log("gates not found after %ds (game updated?) - not patching", timeoutSec); return 0; }

    // 2: scan again after a pause, to rule out reading half-decrypted code
    Sleep(500);
    cancelmod::GateSites g2 = cancelmod::ScanText(text, size);
    if (!g2.found || g2.gate1 != g.gate1) { Log("second scan disagreed - not patching"); return 0; }

    // 3: install now; until armed, the stubs only run the original code
    Install(text, g2);

    // 4: hotkey poll
    if (hotkeyVk == 0 && !debugLog) return 0;
    bool prevDown = false;
    for (int tick = 0;; ++tick) {
        if (debugLog && (tick % 200) == 0)
            Log("fires: dodge=%lu mist=%lu block=%lu gate2=%lu",
                g_cnt_dodge, g_cnt_mist, g_cnt_block, g_cnt_g2);
        Sleep(50);
        if (!hotkeyVk) continue;
        bool down = (GetAsyncKeyState(hotkeyVk) & 0x8000) != 0;
        if (down && !prevDown) {
            g_flags_armed = g_flags_armed ? 0 : 1;
            Log("cancels %s", g_flags_armed ? "ON" : "OFF");
        }
        prevDown = down;
    }
}

// ----------------------------------------------------------------- entry ---
static void InitDir(HMODULE self) {
    g_self = self;
    WCHAR exe[MAX_PATH];
    GetModuleFileNameW(self, exe, MAX_PATH);
    WCHAR* slash = wcsrchr(exe, L'\\');
    if (slash) *slash = 0;
    wcscpy_s(g_dir, exe);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        InitDir(hModule);
        HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
    return TRUE;
}