; xmmchk.asm - XMM register integrity probe (N16u). Claude, 2026-11-30.
; void xmm_check(const BYTE pat[256], ULONG64 spins, BYTE out[256])
;   loads xmm0-15 from pat, spins (interrupts, context switches and VM exits happen meanwhile),
;   then stores xmm0-15 to out. The caller compares out with pat.
.code
xmm_check PROC
        sub     rsp, 0A8h
        movdqu  [rsp+00h], xmm6
        movdqu  [rsp+10h], xmm7
        movdqu  [rsp+20h], xmm8
        movdqu  [rsp+30h], xmm9
        movdqu  [rsp+40h], xmm10
        movdqu  [rsp+50h], xmm11
        movdqu  [rsp+60h], xmm12
        movdqu  [rsp+70h], xmm13
        movdqu  [rsp+80h], xmm14
        movdqu  [rsp+90h], xmm15
        movdqu  xmm0,  [rcx+000h]
        movdqu  xmm1,  [rcx+010h]
        movdqu  xmm2,  [rcx+020h]
        movdqu  xmm3,  [rcx+030h]
        movdqu  xmm4,  [rcx+040h]
        movdqu  xmm5,  [rcx+050h]
        movdqu  xmm6,  [rcx+060h]
        movdqu  xmm7,  [rcx+070h]
        movdqu  xmm8,  [rcx+080h]
        movdqu  xmm9,  [rcx+090h]
        movdqu  xmm10, [rcx+0A0h]
        movdqu  xmm11, [rcx+0B0h]
        movdqu  xmm12, [rcx+0C0h]
        movdqu  xmm13, [rcx+0D0h]
        movdqu  xmm14, [rcx+0E0h]
        movdqu  xmm15, [rcx+0F0h]
spin:   pause
        dec     rdx
        jnz     spin
        movdqu  [r8+000h], xmm0
        movdqu  [r8+010h], xmm1
        movdqu  [r8+020h], xmm2
        movdqu  [r8+030h], xmm3
        movdqu  [r8+040h], xmm4
        movdqu  [r8+050h], xmm5
        movdqu  [r8+060h], xmm6
        movdqu  [r8+070h], xmm7
        movdqu  [r8+080h], xmm8
        movdqu  [r8+090h], xmm9
        movdqu  [r8+0A0h], xmm10
        movdqu  [r8+0B0h], xmm11
        movdqu  [r8+0C0h], xmm12
        movdqu  [r8+0D0h], xmm13
        movdqu  [r8+0E0h], xmm14
        movdqu  [r8+0F0h], xmm15
        movdqu  xmm6,  [rsp+00h]
        movdqu  xmm7,  [rsp+10h]
        movdqu  xmm8,  [rsp+20h]
        movdqu  xmm9,  [rsp+30h]
        movdqu  xmm10, [rsp+40h]
        movdqu  xmm11, [rsp+50h]
        movdqu  xmm12, [rsp+60h]
        movdqu  xmm13, [rsp+70h]
        movdqu  xmm14, [rsp+80h]
        movdqu  xmm15, [rsp+90h]
        add     rsp, 0A8h
        ret
xmm_check ENDP
END
