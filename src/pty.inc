# pty.inc — PTY allocation, host terminal raw mode, and window size sync

.ifndef AMBER_PTY_INC
.equ AMBER_PTY_INC, 1

.include "std/syscall.inc"
.include "mem/mem.inc"
.include "src/const.inc"

.section .rodata
amber_dev_ptmx:
    .asciz "/dev/ptmx"
amber_dev_pts_prefix:
    .asciz "/dev/pts/"
amber_term_reset_seq:
    .ascii "\033[?1049l\033[?25h\033[?1000l\033[?1002l\033[?1003l\033[?1006l\033[?2004l\033[0m"
.equ AMBER_TERM_RESET_LEN, . - amber_term_reset_seq

.section .bss
.align 8
amber_orig_termios:
    .skip 64
amber_raw_termios:
    .skip 64
amber_is_tty:
    .quad 0
amber_had_tty:
    .quad 0
amber_jiggle_pending:
    .quad 0
amber_pts_path:
    .skip 64

# Allocates a PTY pair -> rax = master_fd (or <0 on err), rdx = slave_fd
.section .text.amber_pty_open,"axG",@progbits,amber_pty_open,comdat
.globl amber_pty_open
amber_pty_open:
    pushq %r12
    pushq %r13
    subq  $16, %rsp

    # master_fd = open("/dev/ptmx", O_RDWR | O_NOCTTY | O_CLOEXEC)
    movq  $LINUX_OPEN, %rax
    leaq  amber_dev_ptmx(%rip), %rdi
    movq  $(LINUX_O_RDWR | AMBER_O_NOCTTY | AMBER_O_CLOEXEC), %rsi
    xorq  %rdx, %rdx
    syscall
    cmpq  $0, %rax
    jl    9f
    movq  %rax, %r12

    # unlockpt: ioctl(master_fd, TIOCSPTLCK, &zero)
    movl  $0, (%rsp)
    movq  $LINUX_IOCTL, %rax
    movq  %r12, %rdi
    movq  $AMBER_TIOCSPTLCK, %rsi
    movq  %rsp, %rdx
    syscall
    cmpq  $0, %rax
    jl    8f

    # pts number: ioctl(master_fd, TIOCGPTN, &ptn)
    movl  $0, 4(%rsp)
    movq  $LINUX_IOCTL, %rax
    movq  %r12, %rdi
    movq  $AMBER_TIOCGPTN, %rsi
    leaq  4(%rsp), %rdx
    syscall
    cmpq  $0, %rax
    jl    8f

    # Build "/dev/pts/<ptn>"
    leaq  amber_pts_path(%rip), %rdi
    leaq  amber_dev_pts_prefix(%rip), %rsi
    call  mem_strcpy
    movq  %rax, %r13
    movl  4(%rsp), %edi
    movq  %r13, %rsi
    call  mem_u64_to_dec

    # slave_fd = open("/dev/pts/<ptn>", O_RDWR | O_NOCTTY)
    movq  $LINUX_OPEN, %rax
    leaq  amber_pts_path(%rip), %rdi
    movq  $(LINUX_O_RDWR | AMBER_O_NOCTTY), %rsi
    xorq  %rdx, %rdx
    syscall
    cmpq  $0, %rax
    jl    8f

    movq  %rax, %rdx
    movq  %r12, %rax
    jmp   9f

8:
    pushq %rax
    movq  $LINUX_CLOSE, %rax
    movq  %r12, %rdi
    syscall
    popq  %rax
9:
    addq  $16, %rsp
    popq  %r13
    popq  %r12
    ret

# Saves host stdin termios and switches stdin to raw mode if it is a TTY
.section .text.amber_term_enter_raw,"axG",@progbits,amber_term_enter_raw,comdat
.globl amber_term_enter_raw
amber_term_enter_raw:
    movq  $LINUX_IOCTL, %rax
    movq  $LINUX_STDIN, %rdi
    movq  $AMBER_TCGETS, %rsi
    leaq  amber_orig_termios(%rip), %rdx
    syscall
    cmpq  $0, %rax
    jl    1f

    movq  $1, amber_is_tty(%rip)
    movq  $1, amber_had_tty(%rip)
    leaq  amber_raw_termios(%rip), %rdi
    leaq  amber_orig_termios(%rip), %rsi
    movq  $64, %rdx
    call  mem_memcpy

    leaq  amber_raw_termios(%rip), %r8
    andl  $(~AMBER_RAW_IFLAG_CLEAR), 0(%r8)
    andl  $(~AMBER_RAW_OFLAG_CLEAR), 4(%r8)
    andl  $(~AMBER_RAW_CFLAG_CLEAR), 8(%r8)
    orl   $AMBER_RAW_CFLAG_CS8, 8(%r8)
    andl  $(~AMBER_RAW_LFLAG_CLEAR), 12(%r8)
    # VMIN (c_cc[6] at offset 17+6=23) = 1, VTIME (c_cc[5] at offset 17+5=22) = 0
    movb  $0, 22(%r8)
    movb  $1, 23(%r8)

    movq  $LINUX_IOCTL, %rax
    movq  $LINUX_STDIN, %rdi
    movq  $AMBER_TCSETS, %rsi
    leaq  amber_raw_termios(%rip), %rdx
    syscall
    ret
1:
    movq  $0, amber_is_tty(%rip)
    ret

# Resets TUI terminal modes (alt-screen, cursor, mouse, bracketed paste, SGR) on exit
.section .text.amber_term_reset_screen,"axG",@progbits,amber_term_reset_screen,comdat
.globl amber_term_reset_screen
amber_term_reset_screen:
    cmpq  $0, amber_had_tty(%rip)
    je    1f
    movq  $0, amber_had_tty(%rip)
    movq  $LINUX_WRITE, %rax
    movq  $LINUX_STDOUT, %rdi
    leaq  amber_term_reset_seq(%rip), %rsi
    movq  $AMBER_TERM_RESET_LEN, %rdx
    syscall
1:
    ret

# Restores original host termios if raw mode was entered
.section .text.amber_term_restore,"axG",@progbits,amber_term_restore,comdat
.globl amber_term_restore
amber_term_restore:
    cmpq  $0, amber_is_tty(%rip)
    je    1f
    movq  $LINUX_IOCTL, %rax
    movq  $LINUX_STDIN, %rdi
    movq  $AMBER_TCSETS, %rsi
    leaq  amber_orig_termios(%rip), %rdx
    syscall
    movq  $0, amber_is_tty(%rip)
1:
    ret

# rdi = master_fd -> copies host stdin winsize to PTY master
.section .text.amber_pty_sync_winsize,"axG",@progbits,amber_pty_sync_winsize,comdat
.globl amber_pty_sync_winsize
amber_pty_sync_winsize:
    pushq %r12
    subq  $16, %rsp
    movq  %rdi, %r12

    movq  $LINUX_IOCTL, %rax
    movq  $LINUX_STDIN, %rdi
    movq  $AMBER_TIOCGWINSZ, %rsi
    movq  %rsp, %rdx
    syscall
    cmpq  $0, %rax
    jl    1f

    movq  $LINUX_IOCTL, %rax
    movq  %r12, %rdi
    movq  $AMBER_TIOCSWINSZ, %rsi
    movq  %rsp, %rdx
    syscall
1:
    addq  $16, %rsp
    popq  %r12
    ret

# rdi = master_fd -> sets PTY winsize to (rows, cols - 1) to force diff-based TUIs to full-redraw
.section .text.amber_pty_jiggle_winsize,"axG",@progbits,amber_pty_jiggle_winsize,comdat
.globl amber_pty_jiggle_winsize
amber_pty_jiggle_winsize:
    pushq %r12
    subq  $16, %rsp
    movq  %rdi, %r12

    movq  $LINUX_IOCTL, %rax
    movq  $LINUX_STDIN, %rdi
    movq  $AMBER_TIOCGWINSZ, %rsi
    movq  %rsp, %rdx
    syscall
    cmpq  $0, %rax
    jl    1f

    cmpw  $2, 2(%rsp)
    jbe   2f
    decw  2(%rsp)
2:
    movq  $LINUX_IOCTL, %rax
    movq  %r12, %rdi
    movq  $AMBER_TIOCSWINSZ, %rsi
    movq  %rsp, %rdx
    syscall
1:
    addq  $16, %rsp
    popq  %r12
    ret

.endif
