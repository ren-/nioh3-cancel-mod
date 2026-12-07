// Nioh 3 Cancel Mod - signature scanner for the two cancel gates.
// Pure logic, no process state: it works on a raw .text image, so the same
// code serves the in-game installer and the offline scanner_test tool.
#pragma once
#include <cstdint>
#include <cstddef>

namespace cancelmod {

struct GateSites {
    uintptr_t gate1;      // offset of `call [rax+0x128]` (6 bytes) inside the buffer
    uintptr_t gate2;      // offset of `cmp byte [reg+0x19],2; jne rel8`
    int8_t    jneRel8;    // displacement of the gate2 jne
    int       objReg;     // 0 = rbp form (current builds), 1 = r14 form (older builds)
    bool      found;
};

// Scans `text` (length `size`) for the cancel-gate structure:
//   gate1: FF 90 28 01 00 00        call [rax+0x128]
//          84 C0 0F 84              test al,al; je rel32
//          + `BA 15 01 00 00` (mov edx,0x115) within the next 24 bytes
//   gate2 (within 0x220 bytes after gate1):
//          80 7D 19 02 75 xx 48 8B 06       (rbp form)
//          41 80 7E 19 02 75 xx 48 8B 06    (r14 form)
//          followed later by FF 90 F0 00 00 00 (call [rax+0xF0])
// Returns found=true only when exactly one gate1 candidate passes the full
// filter. Any ambiguity aborts, and the caller leaves the game untouched.
GateSites ScanText(const uint8_t* text, size_t size);

} // namespace cancelmod