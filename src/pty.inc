# pty.inc — PTY allocation, host terminal raw mode, and window size sync

.ifndef AMBER_PTY_INC
.equ AMBER_PTY_INC, 1
.include "gas-macros/stack.inc"
.include "gas-macros/elf.inc"

.include "src/const.inc"
.include "asmr-reuse/std/std_write.inc"

# Prepare a new child session and connect stdin, stdout and stderr to the PTY.
# Requires a writable qword at (%rsp) for the signal mask.
.macro amber_child_tty slave_fd, master_fd, sig_fd
    # Unblock all signals
    movq  $0, (%rsp)
    movq  $AMBER_SYS_RT_SIGPROCMASK, %rax
    movq  $AMBER_SIG_SETMASK, %rdi
    movq  %rsp, %rsi
    xorq  %rdx, %rdx
    movq  $8, %r10
    syscall

    # New session + controlling tty on the slave fd
    linux_syscall0 $AMBER_SYS_SETSID
    movq  $LINUX_IOCTL, %rax
    movq  \slave_fd, %rdi
    movq  $AMBER_TIOCSCTTY, %rsi
    xorq  %rdx, %rdx
    syscall

    # dup2 the slave fd -> 0, 1, 2
    linux_syscall2 $LINUX_DUP2, \slave_fd, $0
    linux_syscall2 $LINUX_DUP2, \slave_fd, $1
    linux_syscall2 $LINUX_DUP2, \slave_fd, $2

    cmpq  $2, \slave_fd
    jle   3f
    linux_syscall1 $LINUX_CLOSE, \slave_fd
3:
    linux_syscall1 $LINUX_CLOSE, \master_fd
    linux_syscall1 $LINUX_CLOSE, \sig_fd
.endm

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
.gas_comdat amber_pty_open
.globl amber_pty_open
amber_pty_open:
    gas_push r12, r13
    subq  $16, %rsp

    # master_fd = open("/dev/ptmx", O_RDWR | O_NOCTTY | O_CLOEXEC)
    movq  $LINUX_OPEN, %rax
    leaq  amber_dev_ptmx(%rip), %rdi
    movq  $(LINUX_O_RDWR | AMBER_O_NOCTTY | AMBER_O_CLOEXEC), %rsi
    xorq  %rdx, %rdx
    syscall
    testq %rax, %rax
    jl    9f
    movq  %rax, %r12

    # unlockpt: ioctl(master_fd, TIOCSPTLCK, &zero)
    movl  $0, (%rsp)
    linux_syscall3 $LINUX_IOCTL, %r12, $AMBER_TIOCSPTLCK, %rsp
    testq %rax, %rax
    jl    8f

    # pts number: ioctl(master_fd, TIOCGPTN, &ptn)
    movl  $0, 4(%rsp)
    movq  $LINUX_IOCTL, %rax
    movq  %r12, %rdi
    movq  $AMBER_TIOCGPTN, %rsi
    leaq  4(%rsp), %rdx
    syscall
    testq %rax, %rax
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
    testq %rax, %rax
    jl    8f

    movq  %rax, %rdx
    movq  %r12, %rax
    jmp   9f

8:
    pushq %rax
    linux_syscall1 $LINUX_CLOSE, %r12
    gas_pop rax
9:
    addq  $16, %rsp
    gas_pop r13, r12
    ret

# Saves host stdin termios and switches stdin to raw mode if it is a TTY
.gas_comdat amber_term_enter_raw
.globl amber_term_enter_raw
amber_term_enter_raw:
    leaq  amber_orig_termios(%rip), %rdx
    linux_syscall2 $LINUX_IOCTL, $LINUX_STDIN, $AMBER_TCGETS
    testq %rax, %rax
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

    leaq  amber_raw_termios(%rip), %rdx
    linux_syscall2 $LINUX_IOCTL, $LINUX_STDIN, $AMBER_TCSETS
    ret
1:
    movq  $0, amber_is_tty(%rip)
    ret

# Resets TUI terminal modes (alt-screen, cursor, mouse, bracketed paste, SGR) on exit
.gas_comdat amber_term_reset_screen
.globl amber_term_reset_screen
amber_term_reset_screen:
    cmpq  $0, amber_had_tty(%rip)
    je    1f
    movq  $0, amber_had_tty(%rip)
    std_write $LINUX_STDOUT, amber_term_reset_seq, $AMBER_TERM_RESET_LEN
1:
    ret

# Restores original host termios if raw mode was entered
.gas_comdat amber_term_restore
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

.macro amber_read_winsize failed
    linux_syscall3 $LINUX_IOCTL, $LINUX_STDIN, $AMBER_TIOCGWINSZ, %rsp
    testq %rax, %rax
    jl    \failed
.endm

# rdi = master_fd -> copies host stdin winsize to PTY master
.gas_comdat amber_pty_sync_winsize
.globl amber_pty_sync_winsize
amber_pty_sync_winsize:
    gas_push r12
    subq  $16, %rsp
    movq  %rdi, %r12

    amber_read_winsize 1f

    linux_syscall3 $LINUX_IOCTL, %r12, $AMBER_TIOCSWINSZ, %rsp
1:
    addq  $16, %rsp
    gas_pop r12
    ret

# rdi = master_fd -> sets PTY winsize to (rows, cols - 1) to force diff-based TUIs to full-redraw
.gas_comdat amber_pty_jiggle_winsize
.globl amber_pty_jiggle_winsize
amber_pty_jiggle_winsize:
    gas_push r12
    subq  $16, %rsp
    movq  %rdi, %r12

    movq  $0, (%rsp)          # Initialize struct winsize before reading its columns.
    amber_read_winsize 1f

    cmpw  $2, 2(%rsp)
    jbe   2f
    decw  2(%rsp)
2:
    linux_syscall3 $LINUX_IOCTL, %r12, $AMBER_TIOCSWINSZ, %rsp
1:
    addq  $16, %rsp
    gas_pop r12
    ret

.purgem amber_read_winsize
.endif
