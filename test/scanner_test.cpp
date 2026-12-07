// Offline verification of the shipped scanner: runs the exact ScanText() the
// DLL uses against the raw bytes of an unpacked Nioh3 image and prints the
// located sites. Exit 0 = gates found; exit 1 = not found / ambiguity.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "scanner.h"

static unsigned char* readFile(const char* path, size_t* len) {
    FILE* f = fopen(path, "rb");
    if (!f) return nullptr;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    auto* buf = (unsigned char*)malloc(n);
    if (fread(buf, 1, n, f) != (size_t)n) { fclose(f); free(buf); return nullptr; }
    fclose(f); *len = (size_t)n; return buf;
}

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: scanner_test <unpacked.exe>\n"); return 1; }
    size_t len; unsigned char* buf = readFile(argv[1], &len);
    if (!buf) { printf("cannot read %s\n", argv[1]); return 1; }

    // locate .text in the file image (raw offset)
    unsigned int e_lfanew = *(unsigned int*)(buf + 0x3C);
    unsigned short nsec = *(unsigned short*)(buf + e_lfanew + 6);
    unsigned short optsz = *(unsigned short*)(buf + e_lfanew + 20);
    unsigned char* sec = buf + e_lfanew + 24 + optsz;
    unsigned char* text = nullptr; unsigned int tlen = 0; unsigned int trva = 0;
    for (int i = 0; i < nsec; ++i) {
        if (memcmp(sec + i * 40, ".text", 5) == 0) {
            trva   = *(unsigned int*)(sec + i * 40 + 12);
            tlen   = *(unsigned int*)(sec + i * 40 + 8);
            text   = buf + *(unsigned int*)(sec + i * 40 + 20);
            break;
        }
    }
    if (!text) { printf("no .text\n"); return 1; }

    cancelmod::GateSites g = cancelmod::ScanText(text, tlen);
    if (!g.found) { printf("GATES NOT FOUND (found=%d)\n", g.found); return 1; }
    printf("gate1 file-RVA 0x%X (offset in .text 0x%zX)\n", trva + (unsigned)g.gate1, g.gate1);
    printf("gate2 file-RVA 0x%X (offset in .text 0x%zX)\n", trva + (unsigned)g.gate2, g.gate2);
    printf("gate2 object reg: %s   jne rel8: %d\n", g.objReg == 0 ? "rbp" : "r14", (int)g.jneRel8);
    printf("gate2 fall RVA 0x%X  branch RVA 0x%X\n",
           trva + (unsigned)(g.gate2 + (g.objReg == 0 ? 6 : 7)),
           trva + (unsigned)(g.gate2 + (g.objReg == 0 ? 6 : 7) + (int8_t)g.jneRel8));
    free(buf);
    return 0;
}
