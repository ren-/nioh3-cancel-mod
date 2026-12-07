#include "scanner.h"
#include <cstring>

namespace cancelmod {

static bool matchesAt(const uint8_t* p, const uint8_t* pat, size_t n) {
    return memcmp(p, pat, n) == 0;
}

static const uint8_t* findBytes(const uint8_t* hay, size_t hayLen,
                                const uint8_t* pat, size_t patLen) {
    if (patLen == 0 || hayLen < patLen) return nullptr;
    const uint8_t* end = hay + hayLen - patLen;
    for (const uint8_t* p = hay; p <= end; ++p)
        if (p[0] == pat[0] && memcmp(p, pat, patLen) == 0) return p;
    return nullptr;
}

GateSites ScanText(const uint8_t* text, size_t size) {
    GateSites out{};
    // gate1 prologue: call [rax+0x128]; test al,al; je rel32
    static const uint8_t kGate1[10] = {0xFF,0x90,0x28,0x01,0x00,0x00,0x84,0xC0,0x0F,0x84};
    // mov edx,0x115 (state-context id immediately after the je target block)
    static const uint8_t kCtx115[5]  = {0xBA,0x15,0x01,0x00,0x00};
    // gate2 rbp form: cmp byte [rbp+0x19],2; jne rel8; mov rax,[rsi]
    static const uint8_t kGate2Rbp[6] = {0x80,0x7D,0x19,0x02,0x75,0x00};
    static const uint8_t kGate2RbpTail[3] = {0x48,0x8B,0x06};
    // gate2 r14 form: cmp byte [r14+0x19],2; jne rel8; mov rax,[rsi]
    static const uint8_t kGate2R14[7] = {0x41,0x80,0x7E,0x19,0x02,0x75,0x00};
    static const uint8_t kGate2R14Tail[3] = {0x48,0x8B,0x06};
    // call [rax+0xF0] — structural sibling call that closes the gate region
    static const uint8_t kCallF0[6] = {0xFF,0x90,0xF0,0x00,0x00,0x00};

    const size_t kWindow = 0x220;
    int candidates = 0;
    GateSites hit{};

    if (size < kWindow + 32) return out;

    for (size_t i = 0; i + kWindow <= size; ++i) {
        if (!matchesAt(text + i, kGate1, sizeof kGate1)) continue;
        // mov edx,0x115 must appear within 24 bytes after the 10-byte prologue
        bool ctxOk = false;
        for (size_t k = i + sizeof kGate1;
             k + sizeof kCtx115 <= i + sizeof kGate1 + 24; ++k) {
            if (matchesAt(text + k, kCtx115, sizeof kCtx115)) { ctxOk = true; break; }
        }
        if (!ctxOk) continue;

        // gate2 + the [rax+0xF0] sibling call within the window
        bool structOk = false;
        for (size_t j = i + sizeof kGate1; j + 10 <= i + kWindow; ++j) {
            int reg = -1; size_t cmpLen = 0;
            if (matchesAt(text + j, kGate2Rbp, 5) && text[j+5] != 0) {
                if (matchesAt(text + j + 6, kGate2RbpTail, 3)) { reg = 0; cmpLen = 6; }
            } else if (matchesAt(text + j, kGate2R14, 6) && text[j+6] != 0) {
                if (matchesAt(text + j + 7, kGate2R14Tail, 3)) { reg = 1; cmpLen = 7; }
            }
            if (reg < 0) continue;
            // call [rax+0xF0] strictly after the gate2 pair
            const uint8_t* f0 = findBytes(text + j + cmpLen,
                                          (i + kWindow) - (j + cmpLen),
                                          kCallF0, sizeof kCallF0);
            if (!f0) continue;
            hit.gate1 = i;
            hit.gate2 = j;
            hit.objReg = reg;
            hit.jneRel8 = (int8_t)text[j + (reg == 0 ? 5 : 6)];
            structOk = true;
            break;
        }
        if (!structOk) continue;
        ++candidates;
        if (candidates > 1) { out = GateSites{}; return out; } // ambiguous -> refuse
    }
    if (candidates == 1) { hit.found = true; return hit; }
    return out;
}

} // namespace cancelmod
