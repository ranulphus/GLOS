; GLOS.EXE's resident stub (docs/supervisor.md §2.2): everything of GLOS
; that must stay in conventional memory once the kernel runs. It is written
; to run from any segment (all data through CS, no segment fixups), because
; going resident copies it down to the paragraph after GLOS.EXE's PSP and
; frees the rest of GLOS.EXE: the C code, its runtime and its data.
;
; Far procedures for the C code, before going resident:
;   unsigned long pm_enter(unsigned gdtr, unsigned long cr3, unsigned long src,
;                          unsigned long dst, unsigned long file_dwords,
;                          unsigned long bss_dwords, unsigned long entry,
;                          unsigned long arg)
;       enters protected mode with paging (this code is identity-mapped),
;       copies the kernel image from src to dst (linear) and zeroes its bss,
;       and jumps to entry (CS=08h, DS=ES=SS=10h, ESI=arg). The kernel comes
;       back with a far jump to 38h:_pm_ret, EAX = its result, interrupts off;
;       that leaves protected mode and returns EAX in DX:AX. When the kernel
;       keeps DOS running, it instead resumes this procedure's caller in V86
;       mode at _vm_resume, which returns 10000h.
;   unsigned long glos_call(unsigned fn, unsigned long arg)
;       a call into the kernel from V86 mode (the ARPL at _glos_bp_call
;       raises #UD there). LEAVE comes back through _pm_ret, in real mode.
;   void stub_resident(void)
;       does not return: copies the stub down, tells the kernel (RESIDENT),
;       continues in the copy, shrinks GLOS.EXE's memory block to the PSP and
;       the stub, installs the master environment the C code staged (as the
;       shell), and from then on runs what the kernel says (NEXT): EXEC the
;       program in stub_data, report how it ended, ask again; or, headless
;       with nothing to run, halt until an interrupt and ask again. When the
;       kernel leaves, _pm_ret ends here too: A20 and XMS as found, the
;       GLOS-EXIT line on COM1, INT 21h 4Ch with the kernel's code (31h,
;       the PSP kept, when a program hooked INT 2Fh over GLOS); as the
;       shell, COMSPEC with the fallback tail instead, again and again.
;       With realmode set there is no kernel at all: the same, without the
;       kernel calls (the shell's fallback when GLOS can't start).
; Entry points for the kernel and programs (offsets in bootinfo):
;   _glos_xms_entry  the XMS entry under GLOS: five bytes for hooks, then the
;                    ARPL at _glos_bp_xms; the kernel serves the call and
;                    resumes at the RETF
;   _glos_kill       where the kernel sends a killed program: INT 21h 4CFFh
;                    as that program, on the stack below _glos_kill_top
.586p

GLOS_CALL_NEXT     equ 4
GLOS_CALL_RESIDENT equ 5
GLOS_CALL_DOWN     equ 6

GLOSSTUB segment para public 'STUB' use16
        assume  cs:GLOSSTUB, ds:nothing, es:nothing, ss:nothing

        public  _stub_data, _pm_enter, _pm_ret, _vm_resume, _vm_state, _glos_call, _glos_bp_call
        public  _glos_xms_entry, _glos_bp_xms, _glos_kill, _glos_kill_top, _stub_resident, _stub_end
        public  _glos_bp_dpmi, _glos_bp_nest, _glos_bp_raw, _glos_retf, _glos_int21, _glos_rmcb, _glos_bp_term
        public  _glos_detached

stub_start:

; ---- what the C code fills in (struct stub_data, include/glos/bootinfo.h)
_stub_data label byte
sd_mode         db      0               ; 1: XMS mode
sd_a20init      db      0               ; A20 was on when GLOS started
sd_resident     db      0               ; set once resident: _pm_ret then exits
sd_nxms         db      0
sd_shell        db      0               ; GLOS is the DOS shell: it never ends
sd_realmode     db      0               ; no kernel: EXEC path/tail again and again
sd_extra        dw      0               ; paragraphs kept after the stub (the disk cache's block buffer)
sd_xms          dd      0               ; the XMS driver's entry
sd_handles      dw      4 dup (0)
sd_env_src      dd      0               ; the master environment the C code staged
sd_env_len      dw      0
sd_env_paras    dw      0               ; 0: keep the environment we have
sd_path         db      80 dup (0)      ; EXEC: the program, ASCIIZ
sd_tail         db      128 dup (0)     ; EXEC: length, text, CR
sd_comspec      db      80 dup (0)      ; the shell's fallback: COMSPEC ...
sd_fbtail       db      64 dup (0)      ; ... with this tail
sd_dregs        dw      9 dup (0)       ; NEXT 3: AX BX CX DX SI DI DS ES in, the same and FLAGS out
sd_keep_psp     dw      0               ; leaving with INT 2Fh hooked over: the PSP stays, its 5Ch a JMP FAR
sd_vbe_list     dw      128 dup (0)     ; display modes M7: the VBE mode list a DPMI program is shown (the BIOS's
                                        ; numbers and GLOS's own), 0FFFFh at its end
sd_boot_dl      db      0               ; a native start's disk (the BIOS's number) and its volume's first sector:
sd_boot_lba     dd      0               ; a soft restart (code 200) reads GLOS's boot sector from there
sd_bios_imr     db      2 dup (0)       ; ... with the PICs' masks the BIOS had when the loader started (master, slave)

; ---- the stub's own data
_vm_state label word                    ; the kernel reads these three to resume
save_ss         dw      0
save_sp         dw      0
save_ds         dw      0
new_seg         dw      0
psp_seg         dw      0
exec_sp         dw      0
exit_code       db      0
                db      0
pm_esp          dd      0
p_src           dd      0
p_dst           dd      0
p_filedw        dd      0
p_bssdw         dd      0
p_entry         dd      0
p_arg           dd      0
rm_idtr         dw      3FFh            ; the real-mode interrupt vector table
                dd      0
pblock          dw      0               ; EXEC parameter block: environment (0: a copy of ours)
                dw      offset sd_tail, 0
                dw      offset fcb1, 0
                dw      offset fcb2, 0
fcb1            db      37 dup (0)
fcb2            db      37 dup (0)
msg_exit        db      'GLOS-EXIT code=', 0
msg_nend        db      'GLOS-NATIVE end mode=', 0
msg_a20         db      ' a20=', 0
msg_crlf        db      13, 10, 0
msg_noshell     db      'GLOS-SHELL error=cannot-run', 13, 10
                db      'GLOS is not running, and there is no DOS COMMAND.COM to go on with: restart the PC.', 13, 10, 0

; ---- pm_enter
_pm_enter proc far
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        pushf
        cli
        mov     cs:save_ss, ss
        mov     cs:save_sp, sp
        mov     cs:save_ds, ds
        mov     ax, cs
        mov     cs:rm_cs_imm, ax
        xor     eax, eax                ; the kernel's first stack: below ours
        mov     ax, ss
        shl     eax, 4
        movzx   ecx, sp
        add     eax, ecx
        sub     eax, 64
        mov     cs:pm_esp, eax
        mov     eax, [bp+12]
        mov     cs:p_src, eax
        mov     eax, [bp+16]
        mov     cs:p_dst, eax
        mov     eax, [bp+20]
        mov     cs:p_filedw, eax
        mov     eax, [bp+24]
        mov     cs:p_bssdw, eax
        mov     eax, [bp+28]
        mov     cs:p_entry, eax
        mov     eax, [bp+32]
        mov     cs:p_arg, eax
        mov     eax, [bp+8]
        mov     cr3, eax
        mov     di, [bp+6]
        db      66h                     ; 32-bit GDT base
        lgdt    fword ptr [di]
        mov     eax, cr0
        or      eax, 80000001h          ; PG and PE: this code is identity-mapped
        mov     cr0, eax
        db      0EAh                    ; jmp 38h:pm16 (38h's base is this segment)
        dw      offset pm16
        dw      38h
pm16:
        mov     ax, 10h
        mov     ds, ax
        mov     es, ax
        mov     fs, ax
        mov     gs, ax
        mov     ss, ax
        mov     esp, cs:pm_esp
        cld
        mov     esi, cs:p_src           ; the image, to its linear address
        mov     edi, cs:p_dst
        mov     ecx, cs:p_filedw
        db      67h                     ; 32-bit addressing (ESI, EDI, ECX)
        rep     movsd
        xor     eax, eax                ; then the bss
        mov     ecx, cs:p_bssdw
        db      67h
        rep     stosd
        mov     esi, cs:p_arg
        mov     ebx, cs:p_entry
        mov     eax, 8
        push    eax                     ; 32-bit far return to 08h:entry
        push    ebx
        db      66h
        retf

_pm_ret label near
        mov     bx, 60h                 ; 16-bit data: real-mode limits in the caches
        mov     ds, bx
        mov     es, bx
        mov     fs, bx
        mov     gs, bx
        mov     ss, bx
        mov     ecx, cr0
        and     ecx, 7FFFFFFEh          ; paging and protection off
        mov     cr0, ecx
        db      0EAh                    ; jmp far rm_cs:rm_back
        dw      offset rm_back
rm_cs_imm dw    0
rm_back:
        xor     ecx, ecx
        mov     cr3, ecx
        mov     ss, cs:save_ss
        mov     sp, cs:save_sp
        mov     ds, cs:save_ds
        lidt    fword ptr cs:rm_idtr
        cmp     cs:sd_resident, 0
        jne     stub_exit
        mov     edx, eax
        shr     edx, 16                 ; DX:AX = the kernel's result
        popf
        pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf
_pm_enter endp

; Resumed here in V86 mode with SS:SP and DS as pm_enter saved them.
_vm_resume label near
        mov     ax, 0
        mov     dx, 1                   ; 10000h: running under GLOS
        popf
        pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf

; ---- calls into the kernel: AX = function, EBX = argument; EAX back
_glos_call proc far
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        pushf
        mov     cs:save_ss, ss          ; LEAVE comes back through _pm_ret to here
        mov     cs:save_sp, sp
        mov     cs:save_ds, ds
        mov     ax, [bp+6]
        mov     ebx, [bp+8]
        call    kcall
        mov     edx, eax
        shr     edx, 16
        popf
        pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf
_glos_call endp

kcall proc near
_glos_bp_call label near
        db      63h, 0C0h               ; arpl ax, ax: #UD in V86 mode
        ret
kcall endp

_glos_xms_entry label far
        db      0EBh, 03h, 90h, 90h, 90h        ; jmp short +3: where hooks patch (XMS 3.0)
_glos_bp_xms label near
        db      63h, 0C0h
        retf

_glos_kill label near
        mov     ax, 4CFFh
        int     21h
        jmp     short _glos_kill

; The DPMI host's real-mode side (M4a, kernel/dpmi): ARPLs it recognises.
_glos_bp_dpmi label near                ; INT 2Fh 1687h's mode-switch entry (called far)
        db      63h, 0C0h
_glos_bp_nest label near                ; where the host's nested real-mode calls come back
        db      63h, 0C0h
_glos_bp_raw label near                 ; 0306h: the raw switch to protected mode (jumped to)
        db      63h, 0C0h
_glos_retf label near                   ; 0305h: real-mode state save/restore, nothing to do
        retf
_glos_int21 label near                  ; a client's INT 21h 4Ch, as the program, once the host let go
        int     21h
        jmp     short _glos_int21
_glos_rmcb label near                   ; 0303h: real-mode callbacks, two bytes each
        db      32 dup (63h, 0C0h)
_glos_bp_term label near                ; a client's terminate address (PSP:0Ah): DOS ended it (M4b)
        db      63h, 0C0h

; ---- going resident
_stub_resident proc far
        mov     ah, 62h
        int     21h                     ; BX = our PSP
        mov     cs:psp_seg, bx
        add     bx, 10h
        mov     cs:new_seg, bx          ; the copy's segment
        cld
        push    cs
        pop     ds
        mov     es, bx
        xor     si, si
        xor     di, di
        mov     cx, offset _stub_end
        rep     movsb                   ; downwards: the source lies above its copy
        cmp     cs:sd_realmode, 0
        jne     moved
        mov     ax, GLOS_CALL_RESIDENT  ; from here, where the kernel knows the stub
        movzx   ebx, bx
        call    kcall
        or      ax, ax                  ; or the page of upper memory it copied
        jz      moved                   ; the copy to (docs/upper-memory.md)
        mov     cs:new_seg, ax
moved:  push    cs:new_seg
        push    offset resident
        retf
_stub_resident endp

resident:
        cli
        mov     ax, cs
        mov     ss, ax
        mov     sp, offset stub_stack_top
        mov     ds, ax
        mov     es, ax
        mov     cs:rm_cs_imm, ax
        sti
        mov     es, cs:psp_seg          ; the PSP and the stub; the rest goes back to DOS
        mov     bx, ax
        sub     bx, cs:psp_seg
        cmp     bx, 10h
        mov     bx, (_stub_end - stub_start + 15) / 16 + 10h
        je      keep
        mov     bx, 10h                 ; in a page of upper memory: the PSP alone
keep:   add     bx, cs:sd_extra         ; and the disk cache's block buffer after it
        mov     ah, 4Ah
        int     21h
        mov     cs:sd_resident, 1
        call    set_env
        mov     ebx, 0FFFFFFFFh         ; no program has run yet
next:
        mov     cs:save_ss, ss
        mov     cs:save_sp, sp
        mov     cs:save_ds, ds
        cmp     cs:sd_realmode, 0
        jne     exec
        mov     ax, GLOS_CALL_NEXT
        call    kcall                   ; EAX = 1: EXEC sd_path with sd_tail
        cmp     eax, 3
        je      dcall
        cmp     eax, 4
        je      down
        cmp     eax, 2                  ; 2: nothing yet (the agent): halt until an
        jne     exec                    ; interrupt or a command, then ask again
        sti
        hlt
        mov     ebx, 0FFFFFFFFh         ; nothing ran
        jmp     next
; NEXT 3, the DOS server: INT 21h for the kernel (SFTP), with the registers
; in sd_dregs, which then hold what came back. Only this loop makes one, so
; it never runs while a program does.
dcall:  push    ds
        push    es
        mov     ax, cs:sd_dregs[0]
        mov     bx, cs:sd_dregs[2]
        mov     cx, cs:sd_dregs[4]
        mov     dx, cs:sd_dregs[6]
        mov     si, cs:sd_dregs[8]
        mov     di, cs:sd_dregs[10]
        mov     es, cs:sd_dregs[14]
        mov     ds, cs:sd_dregs[12]
        int     21h
        mov     cs:sd_dregs[0], ax
        mov     cs:sd_dregs[2], bx
        mov     cs:sd_dregs[4], cx
        mov     cs:sd_dregs[6], dx
        mov     cs:sd_dregs[8], si
        mov     cs:sd_dregs[10], di
        mov     cs:sd_dregs[12], ds
        mov     cs:sd_dregs[14], es
        pushf
        pop     cs:sd_dregs[16]
        pop     es
        pop     ds
        mov     ebx, 0FFFFFFFEh         ; a DOS call ran
        jmp     next
; NEXT 4: GLOS leaves, and the stub is in a page of upper memory, which is
; gone once paging is off (docs/upper-memory.md, The way out). It copies
; itself back to conventional memory: after the PSP and the block buffer,
; GLOS's block grown again, or else a block anywhere (ours: 4Ch frees it).
; DOWN with the copy's segment leaves from there; with 0, GLOS stays.
down:   mov     es, cs:psp_seg
        mov     bx, (_stub_end - stub_start + 15) / 16 + 10h
        add     bx, cs:sd_extra
        mov     ah, 4Ah
        int     21h
        jc      d_any
        mov     ax, cs:psp_seg
        add     ax, 10h
        add     ax, cs:sd_extra
        jmp     short d_copy
d_any:  mov     bx, (_stub_end - stub_start + 15) / 16
        mov     ah, 48h
        int     21h
        jnc     d_copy
        xor     ax, ax
        jmp     short d_tell
d_copy: push    ds
        mov     es, ax
        push    cs
        pop     ds
        xor     si, si
        xor     di, di
        mov     cx, offset _stub_end
        cld
        rep     movsb
        pop     ds
        mov     es:rm_cs_imm, ax        ; _pm_ret's far jump lands in the copy
        mov     es:new_seg, ax
d_tell: movzx   ebx, ax
        mov     ax, GLOS_CALL_DOWN      ; doesn't come back unless GLOS stays
        call    kcall
        mov     ebx, 0FFFFFFFFh
        jmp     next
exec:   push    cs
        pop     ds
        push    cs
        pop     es
        mov     si, offset sd_tail + 1  ; the FCBs from the tail, as COMMAND.COM does
        mov     di, offset fcb1
        mov     ax, 2901h
        int     21h
        mov     di, offset fcb2
        mov     ax, 2901h
        int     21h
        mov     ax, cs
        mov     word ptr pblock[4], ax
        mov     word ptr pblock[8], ax
        mov     word ptr pblock[12], ax
        mov     cs:exec_sp, sp
        mov     dx, offset sd_path
        mov     bx, offset pblock
        mov     ax, 4B00h
        int     21h
        cli                             ; DOS 2 lost SS:SP across EXEC
        mov     bx, cs
        mov     ss, bx
        mov     sp, cs:exec_sp
        mov     ds, bx
        sti
        jc      cannot
        mov     ah, 4Dh                 ; AH = how it ended, AL = its code
        int     21h
        movzx   ebx, ax
        jmp     next
; The program EXECed last has become a GLOS app (M6, kernel/app/app.c): it
; runs on in a thread of its own, and the kernel sends the system VM here
; from it, on the kill stack. DOS still has the program as our child; there
; is no exit code to ask for.
_glos_detached label near
        cli
        mov     bx, cs
        mov     ss, bx
        mov     sp, cs:exec_sp
        mov     ds, bx
        mov     es, bx
        sti
        mov     ebx, 0FFFFFFFDh
        jmp     next
cannot:
        movzx   ebx, ax
        or      ebx, 10000h
        cmp     cs:sd_realmode, 0
        je      next
        mov     si, offset msg_noshell  ; no kernel and no COMMAND.COM: nothing more to do
        call    puts
halt:   sti
        hlt
        jmp     halt

; The master environment, as the shell: a block just above the stub, filled
; with what the C code staged in its (now free, still intact) data, and then
; grown to its full size. Allocating only what the text needs first keeps
; DOS's new arena header below the staged text while it is copied.
set_env proc near
        mov     cx, cs:sd_env_len
        or      cx, cx
        jz      se_done
        mov     bx, cx
        add     bx, 15
        shr     bx, 4
        mov     ah, 48h
        int     21h
        jc      se_done
        mov     es, ax
        lds     si, cs:sd_env_src
        xor     di, di
        cld
        rep     movsb
        mov     bx, cs:sd_env_paras
        mov     ah, 4Ah
        int     21h                     ; ES: the new block, grown in place
        mov     ax, es
        mov     es, cs:psp_seg
        mov     bx, es:[2Ch]            ; the environment DOS gave us ...
        mov     es:[2Ch], ax            ; ... is replaced, and freed
        or      bx, bx
        jz      se_done
        mov     es, bx
        mov     ah, 49h
        int     21h
se_done:
        push    cs
        pop     ds
        push    cs
        pop     es
        ret
set_env endp

; ---- the end: back in real mode, interrupts off, EAX = the kernel's code
stub_exit:
        mov     cs:exit_code, al
        mov     ax, cs
        mov     ds, ax
        mov     ss, ax
        mov     sp, offset stub_stack_top
        cmp     sd_shell, 2             ; a native boot: no DOS to go back to, and the vectors GLOS's own DOS and
        je      exit_quiet              ; its programs set are no one's now: interrupts stay off to the end
        sti                             ; (nothing after needs them: COM1, INT 10h's teletype, the KBC's reset)
exit_quiet:
        assume  ds:GLOSSTUB
        cmp     sd_mode, 1
        jne     raw_a20
        mov     ah, 06h                 ; XMS: local A20 disable, then each block
        call    dword ptr sd_xms
        movzx   si, sd_nxms
xms_next:
        or      si, si
        jz      report
        dec     si
        mov     bx, si
        shl     bx, 1
        push    si
        mov     dx, sd_handles[bx]
        push    dx
        mov     ah, 0Dh                 ; unlock
        call    dword ptr sd_xms
        pop     dx
        mov     ah, 0Ah                 ; free
        call    dword ptr sd_xms
        pop     si
        jmp     xms_next
raw_a20:
        cmp     sd_a20init, 0
        jne     report
        cli
        in      al, 92h                 ; fast A20 off, never the reset bit
        and     al, 0FCh
        out     92h, al
        call    a20_test
        jz      a20_done
        call    kbc_wait
        mov     al, 0D1h
        out     64h, al
        call    kbc_wait
        mov     al, 0DDh
        out     60h, al
        call    kbc_wait
a20_done:
        cmp     sd_shell, 2
        je      report
        sti
report:
        cmp     sd_shell, 2             ; a native boot: the screen GLOS leaves, the BIOS's video mode (as VMODE
        jne     report_exit             ; says it after GLOS.EXE under a DOS), first; the loader's C code that
        mov     si, offset msg_nend     ; said it there never runs again once the stub is resident (2026-11-25)
        call    puts
        push    es
        mov     ax, 40h
        mov     es, ax
        mov     al, es:[49h]
        pop     es
        call    puthex
        mov     si, offset msg_crlf
        call    puts
report_exit:
        mov     si, offset msg_exit
        call    puts
        mov     al, exit_code
        call    putdec
        mov     si, offset msg_a20
        call    puts
        call    a20_test
        mov     al, '1'
        jnz     a20_put
        mov     al, '0'
a20_put:
        call    putc
        mov     si, offset msg_crlf
        call    puts
        cmp     sd_shell, 2             ; a native boot: nothing is under GLOS to go back to
        je      native_end
        cmp     sd_shell, 0
        jne     shell_on
        cmp     sd_keep_psp, 0          ; INT 2Fh hooked over GLOS: PSP:5Ch is a JMP FAR on down the
        jne     keep_psp                ; chain now, and the hooker still calls it
        mov     al, exit_code
        mov     ah, 4Ch
        int     21h
keep_psp:                               ; so the PSP alone stays resident: its files closed (a TSR's stay
        mov     bx, 5                   ; open), the environment and the stub given back
close_next:
        mov     ah, 3Eh
        int     21h                     ; (a handle that isn't open: an error, nothing more)
        inc     bx
        cmp     bx, 20
        jb      close_next
        mov     es, psp_seg
        xor     ax, ax
        xchg    ax, es:[2Ch]
        or      ax, ax
        jz      env_done
        mov     es, ax
        mov     ah, 49h
        int     21h
env_done:
        mov     ax, cs
        mov     bx, psp_seg
        add     bx, 10h
        cmp     ax, bx
        je      keep_now                ; the stub follows the PSP in its block: 31h gives it back
        push    cs
        pop     es
        mov     ah, 49h                 ; a block of its own (the stub copied down through 48h): unused
        int     21h                     ; from here to the 31h
keep_now:
        mov     dx, 10h                 ; 256 bytes, the PSP
        mov     al, exit_code
        mov     ah, 31h
        int     21h
; A native boot's end (GLOSLDR.SYS started GLOS: docs/v1/native-dos.md): with code 200 (glos restart) GLOS
; starts again without the BIOS (the owner's choice, 2026-12-10: p4cuda's GRUB starts Ubuntu by default, so a reset
; never came back to GLOS): the kernel has put the vectors and the BIOS's data (0000h-04FFh) back as it found them
; and given the drives' interrupts back; here the timer at 18.2 Hz again, text mode, GLOS's boot sector read from
; the volume's first sector by INT 13h to 0000:7C00h, 0040:00F0h marked "GLSR" for the loader (GLOS-BOOT
; restart=soft), and the sector started as the BIOS starts one (DL the disk). A read that fails, or no boot sector:
; the keyboard controller's reset, as before. Otherwise (glos exit) it says so on the screen and stops.
native_end:
        cmp     exit_code, 200
        jne     native_stop
        cli
        mov     al, 36h                 ; the timer: channel 0, mode 3, count 0 (18.2 Hz), as the BIOS sets it
        out     43h, al
        xor     al, al
        out     40h, al
        out     40h, al
        mov     al, sd_bios_imr         ; the PICs' masks as the BIOS had them (its disk's interrupt open, as its
        out     21h, al                 ; INT 13h waits for it on a real PC: p4cuda, 2026-12-10)
        mov     al, sd_bios_imr+1
        out     0A1h, al
        sti
        mov     ax, 0003h               ; text mode, by the BIOS (its vectors are its own again)
        int     10h
        mov     si, offset msg_soft
        call    sputs
        mov     dl, sd_boot_dl
        cmp     dl, 80h
        jb      soft_chs                ; (a floppy, or a stick the BIOS starts as one: its first sector by CHS)
        mov     byte ptr soft_try, 3             ; the read made three times, the disk reset by the BIOS before each (GLOS
soft_again:                             ; has driven the drive itself: its block size, its state; the BIOS sets
        mov     ah, 00h                 ; them up again on a reset, as DOS's own retries have it do)
        mov     dl, sd_boot_dl
        int     13h
        mov     si, offset soft_dap
        mov     word ptr [si], 0010h
        mov     word ptr [si+2], 1
        mov     word ptr [si+4], 7C00h
        mov     word ptr [si+6], 0
        mov     eax, sd_boot_lba
        mov     [si+8], eax
        xor     eax, eax
        mov     [si+12], eax
        mov     ah, 42h
        mov     dl, sd_boot_dl
        int     13h
        jnc     soft_read
        mov     soft_err, ah
        dec     byte ptr soft_try
        jnz     soft_again
        mov     ah, 08h                 ; no extended read (a 486's BIOS): CHS by the BIOS's own geometry
        mov     dl, sd_boot_dl
        push    es
        int     13h
        pop     es
        jc      soft_fail
        movzx   ebx, cl
        and     bl, 3Fh                 ; EBX: sectors a track
        jz      soft_fail
        movzx   ecx, dh
        inc     ecx                     ; ECX: heads
        mov     eax, sd_boot_lba
        xor     edx, edx
        div     ebx                     ; EAX: LBA / sectors, EDX: the sector's place in its track
        inc     dx
        mov     si, dx                  ; SI: its sector number (from 1)
        xor     edx, edx
        div     ecx                     ; EAX: the cylinder, EDX: the head
        cmp     eax, 1023
        ja      soft_fail
        mov     dh, dl
        mov     ch, al                  ; the cylinder's low 8 bits ...
        mov     cl, ah
        shl     cl, 6                   ; ... its top 2 in CL's top bits, the sector below them
        mov     ax, si
        or      cl, al
        mov     dl, sd_boot_dl
        push    es
        xor     ax, ax
        mov     es, ax
        mov     bx, 7C00h
        mov     ax, 0201h
        int     13h
        pop     es
        jc      soft_fail_ah
        jmp     soft_read
soft_chs:
        or      dword ptr sd_boot_lba, 0
        jnz     soft_fail               ; (a floppy's volume begins at its first sector)
        push    es
        xor     ax, ax
        mov     es, ax
        mov     bx, 7C00h
        mov     ax, 0201h
        mov     cx, 0001h
        xor     dh, dh
        int     13h
        pop     es
        jc      soft_fail_ah
soft_read:
        push    ds
        xor     ax, ax
        mov     ds, ax
        cmp     word ptr ds:[7DFEh], 0AA55h
        pop     ds
        mov     byte ptr soft_err, 0AAh          ; (no boot sector there: "code AA")
        jne     soft_fail
        mov     si, offset msg_soft_ok
        call    sputs
        mov     si, offset msg_soft_ok
        call    puts
        push    es
        mov     ax, 40h
        mov     es, ax
        mov     dword ptr es:[0F0h], 52534C47h  ; "GLSR"
        pop     es
        mov     dl, sd_boot_dl
        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, 7C00h
        sti
        db      0EAh                    ; JMP FAR 0000:7C00h
        dw      7C00h, 0000h
soft_fail_ah:
        mov     soft_err, ah
soft_fail:                              ; said on the screen and on COM1, left there five seconds (no interrupts
        mov     si, offset msg_soft_bad ; needed: port 61h's refresh bit), then the keyboard controller's reset
        call    sputs
        mov     si, offset msg_soft_bad
        call    puts
        mov     al, soft_err
        call    puthex
        mov     al, soft_err
        call    sputhex
        mov     si, offset msg_soft_reset
        call    sputs
        mov     si, offset msg_soft_reset
        call    puts
        mov     ecx, 333333             ; (its bit 4 turns every 15 us: about five seconds)
        in      al, 61h
        and     al, 10h
        mov     ah, al
soft_wait:
        in      al, 61h
        and     al, 10h
        cmp     al, ah
        je      soft_wait
        mov     ah, al
        dec     ecx
        jnz     soft_wait
        jmp     soft_hard
sputs proc near                         ; CS:SI, ASCIIZ, on the screen (the BIOS's teletype)
sp_next:
        mov     al, cs:[si]
        or      al, al
        jz      sp_done
        push    si
        mov     ah, 0Eh
        xor     bx, bx
        int     10h
        pop     si
        inc     si
        jmp     sp_next
sp_done:
        ret
sputs endp
sputhex proc near                       ; AL as two hex digits, on the screen
        push    ax
        shr     al, 4
        call    sp_dig
        pop     ax
        and     al, 0Fh
sp_dig: add     al, '0'
        cmp     al, '9'
        jbe     sp_put
        add     al, 7
sp_put: mov     ah, 0Eh
        xor     bx, bx
        int     10h
        ret
sputhex endp
soft_try        db      0
soft_err        db      0
msg_soft        db      'GLOS restarts: its own start, without the BIOS', 13, 10, 0
msg_soft_ok     db      'GLOS-SOFT boot sector read', 13, 10, 0
msg_soft_bad    db      13, 10, 'GLOS-SOFT the boot sector could not be read: code ', 0
msg_soft_reset  db      13, 10, 'The PC restarts through the BIOS instead.', 13, 10, 0
soft_dap        db      16 dup (0)      ; (INT 13h 42h's packet)
soft_hard:
        cli
        call    kbc_wait
        mov     al, 0FEh
        out     64h, al
native_stop:
        mov     si, offset msg_stopped
ns_put: mov     al, [si]
        or      al, al
        jz      ns_halt
        mov     ah, 0Eh
        xor     bx, bx
        push    si
        int     10h
        pop     si
        inc     si
        jmp     ns_put
ns_halt:
        cli
        hlt
        jmp     ns_halt
msg_stopped     db      13, 10, 'GLOS has stopped. It is safe to switch this PC off.', 13, 10, 0
shell_on:                               ; the shell never ends: COMMAND.COM from now on
        push    cs
        pop     es
        cld
        mov     si, offset sd_comspec
        mov     di, offset sd_path
        mov     cx, 80
        rep     movsb
        mov     si, offset sd_fbtail
        mov     di, offset sd_tail
        mov     cx, 64
        rep     movsb
        mov     sd_realmode, 1
        mov     ebx, 0FFFFFFFFh
        jmp     next
        assume  ds:nothing

; ZF clear when A20 is on: 0000:0500 and FFFF:0510 are different bytes.
a20_test proc near
        push    ds
        push    es
        push    bx
        xor     ax, ax
        mov     ds, ax
        dec     ax
        mov     es, ax
        mov     bl, ds:[0500h]
        mov     bh, es:[0510h]
        mov     byte ptr es:[0510h], 0A5h
        mov     byte ptr ds:[0500h], 5Ah
        cmp     byte ptr es:[0510h], 5Ah        ; the same byte when A20 is off
        mov     es:[0510h], bh                  ; MOV leaves the flags alone
        mov     ds:[0500h], bl
        pop     bx
        pop     es
        pop     ds
        ret
a20_test endp

kbc_wait proc near
        push    cx
        mov     cx, 0FFFFh
kw:     in      al, 64h
        test    al, 2
        loopnz  kw
        pop     cx
        ret
kbc_wait endp

putc proc near                          ; AL to COM1
        push    cx
        push    ax
        mov     dx, 3FDh
        mov     cx, 0FFFFh
pw:     in      al, dx
        test    al, 20h
        loopz   pw
        pop     ax
        mov     dx, 3F8h
        out     dx, al
        pop     cx
        ret
putc endp

puts proc near                          ; CS:SI, ASCIIZ
ps:     mov     al, cs:[si]
        or      al, al
        jz      pd
        call    putc
        inc     si
        jmp     ps
pd:     ret
puts endp

puthex proc near                        ; AL as two hex digits
        push    ax
        shr     al, 4
        call    hexdig
        pop     ax
        and     al, 0Fh
hexdig: add     al, '0'
        cmp     al, '9'
        jbe     hexput
        add     al, 7
hexput: jmp     putc
puthex endp

putdec proc near                        ; AL in decimal
        xor     ah, ah
        mov     cl, 100
        div     cl
        mov     ch, ah                  ; the remainder
        or      al, al
        jz      tens
        add     al, '0'
        call    putc
        mov     al, ch
        xor     ah, ah
        mov     cl, 10
        div     cl
        jmp     both
tens:   mov     al, ch
        xor     ah, ah
        mov     cl, 10
        div     cl
        or      al, al
        jz      ones
both:   add     al, '0'
        mov     ch, ah
        call    putc
        mov     ah, ch
ones:   mov     al, ah
        add     al, '0'
        call    putc
        ret
putdec endp

        align   2
; The spare stack (bootinfo's kill_sp): the kernel's real-mode calls run on it, the video BIOS's among them.
; 640 bytes (2026-11-26; 256 before): 86Box's PCI G450 BIOS on the 486 went 302 deep at GLOS's way out and
; overwrote putdec just below, so a native end printed "GLOS-EXIT code=" and stopped. The kernel fills it and
; says how deep it went (GLOS-VM kill-stack, kernel/vm/v86.c: KILL_STACK). The resident stub, this included,
; must stay within a 4 KB page of upper memory ([memory] stub_page), and GLOS's own conventional memory with
; the disk cache's buffer within 8 KB (the mem suite): 768 bytes here was 64 too many.
        dw      320 dup (0)
_glos_kill_top label word
        dw      256 dup (0)
stub_stack_top label word

_stub_end label byte

GLOSSTUB ends
        end
