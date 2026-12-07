; Nioh 3 Cancel Mod - cancel-gate stubs (MASM x64).
;
; Gate 1 replaces `call [rax+0x128]` (6 bytes), the game's cancel-eligibility
; virtual call. Register state at the site:
;   rax = vtable of the state context, rcx = this, rdx = candidate action.
; When armed:
;   dodge && word [rdx] == 0x41A  -> AL = 1  (dodge may cancel)
;   block && word [rdx] == 0x42F  -> AL = 1  (ki pulse window; off by default)
;   mist  && word [rdx] == 0x6A2  -> AL = 1  (deflect / mist art may cancel)
;   otherwise AL = original call result.
; The stub is entered by JMP with nothing pushed, so the stack alignment at
; its `call` equals the replaced site's.
;
; Gate 2 replaces `cmp byte [reg+0x19],2; jne rel8` (reg = rbp, or r14 on
; older builds). If the deflect/mist cancel is on and the object's state word
; is 0x6A2, the jne is forced taken; otherwise the original comparison
; decides. The stub implements the jne itself and jumps to the original
; branch or fall-through target.
;
; Disarmed (hotkey off), both stubs are pure passthrough.
EXTERN g_flag_dodge:BYTE
EXTERN g_flag_block:BYTE
EXTERN g_flag_mist:BYTE
EXTERN g_flag_g2:BYTE
EXTERN g_flags_armed:BYTE
EXTERN g_back1:QWORD
EXTERN g_back2_fall:QWORD
EXTERN g_back2_branch:QWORD
EXTERN g_cnt_dodge:DWORD
EXTERN g_cnt_block:DWORD
EXTERN g_cnt_mist:DWORD
EXTERN g_cnt_g2:DWORD
.code

PUBLIC cancel_gate1_stub
cancel_gate1_stub PROC
    cmp  byte ptr [g_flags_armed], 0
    je   DO_ORIG
    cmp  byte ptr [g_flag_dodge], 1
    jne  @F
    cmp  word ptr [rdx], 041Ah
    jne  @F
    inc  dword ptr [g_cnt_dodge]
    jmp  FORCE_YES
@@: cmp  byte ptr [g_flag_block], 1
    jne  @F
    ; Only 0x42F may be forced here. The neighbouring 0x6A7-0x6AA states are
    ; evaluated continuously; forcing them repeats the transition every frame.
    cmp  word ptr [rdx], 042Fh
    jne  @F
    inc  dword ptr [g_cnt_block]
    jmp  FORCE_YES
@@: cmp  byte ptr [g_flag_mist], 1
    jne  DO_ORIG
    cmp  word ptr [rdx], 06A2h
    jne  DO_ORIG
    inc  dword ptr [g_cnt_mist]
    jmp  FORCE_YES
DO_ORIG:
    call qword ptr [rax+128h]          ; original check, rax/rcx untouched
    jmp  qword ptr [g_back1]           ; -> gate1 + 6 (test al,al follows)
FORCE_YES:
    mov  al, 1
    jmp  qword ptr [g_back1]
cancel_gate1_stub ENDP

PUBLIC cancel_gate2_rbp
cancel_gate2_rbp PROC                  ; object in rbp
    cmp  byte ptr [g_flags_armed], 0
    je   G2_REPLICATE                   ; disarmed: pure passthrough
    cmp  byte ptr [g_flag_g2], 1
    jne  G2_REPLICATE
    cmp  word ptr [rbp], 06A2h
    jne  G2_REPLICATE
    inc  dword ptr [g_cnt_g2]
    jmp  qword ptr [g_back2_branch]     ; forced: jne taken
G2_REPLICATE:
    cmp  byte ptr [rbp+19h], 2          ; original compare
    jne  G2_BRANCH
    jmp  qword ptr [g_back2_fall]       ; equal: jne not taken
G2_BRANCH:
    jmp  qword ptr [g_back2_branch]     ; unequal: jne taken
cancel_gate2_rbp ENDP

PUBLIC cancel_gate2_r14
cancel_gate2_r14 PROC                  ; object in r14 (older builds)
    cmp  byte ptr [g_flags_armed], 0
    je   G2B_REPLICATE
    cmp  byte ptr [g_flag_g2], 1
    jne  G2B_REPLICATE
    cmp  word ptr [r14], 06A2h
    jne  G2B_REPLICATE
    inc  dword ptr [g_cnt_g2]
    jmp  qword ptr [g_back2_branch]
G2B_REPLICATE:
    cmp  byte ptr [r14+19h], 2
    jne  G2B_BRANCH
    jmp  qword ptr [g_back2_fall]
G2B_BRANCH:
    jmp  qword ptr [g_back2_branch]
cancel_gate2_r14 ENDP

END