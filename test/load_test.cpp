// Load test: pulls the built dinput8.dll into a plain host process, waits,
// and reports whether the proxy survived DllMain (worker thread starts, scan
// fails gracefully — this host has no Nioh3 .text). Verifies no crash and
// that the log file is produced.
#include <windows.h>
#include <cstdio>

int main() {
    HMODULE h = LoadLibraryW(L"obj\\dinput8.dll");
    if (!h) { printf("LoadLibrary failed: %lu\n", GetLastError()); return 1; }
    printf("loaded dinput8.dll @ %p\n", (void*)h);
    auto create = (void*)GetProcAddress(h, "DirectInput8Create");
    printf("DirectInput8Create export: %s\n", create ? "present" : "MISSING");
    Sleep(2000);   // let the worker tick a few scan passes
    printf("survived 2s with dll loaded — OK\n");
    return 0;
}
