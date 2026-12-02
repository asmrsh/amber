.include "std/syscall.inc"
.include "std/io.inc"
.include "mem/mem.inc"
.include "src/const.inc"
.include "src/state.inc"
.include "src/pty.inc"
.include "src/criu.inc"

.section .rodata
amber_ver_str:
    .asciz "amber 0.1.9\n"
amber_help_str:
    .asciz "amber 0.1.9 — single-slot terminal hibernation capsule (pure x86_64 asm + CRIU)\n\nUSAGE:\n  amber            Thaw saved state if present, otherwise start $SHELL\n  amber freeze     Freeze the currently running amber session\n  amber status     Show current slot state (running / frozen / idle)\n  amber clean      Discard saved frozen state\n  amber -h|--help  Show this help\n  amber -v         Show version\n"
amber_cmd_h:
    .asciz "-h"
amber_cmd_help:
    .asciz "--help"
amber_cmd_v:
    .asciz "-v"
amber_cmd_version:
    .asciz "--version"
amber_cmd_status:
    .asciz "status"
amber_cmd_freeze:
    .asciz "freeze"
amber_cmd_clean:
    .asciz "clean"

amber_msg_unknown:
    .asciz "amber: unknown command (try 'amber --help')\n"
amber_msg_already_running:
    .asciz "amber: session already running\n"
amber_msg_not_running:
    .asciz "amber: no running session\n"
amber_msg_status_running:
    .asciz "running\n"
amber_msg_status_frozen:
    .asciz "frozen\n"
amber_msg_status_idle:
    .asciz "idle\n"
amber_msg_cleaned:
    .asciz "amber: state cleared\n"
amber_msg_frozen_ok:
    .asciz "\namber: frozen\n"
amber_msg_freeze_fail:
    .asciz "\namber: freeze failed (check dump.log in state dir)\n"
amber_msg_freeze_fail_keep:
    .asciz "\r\namber: freeze failed — session kept alive (check ~/.local/state/amber/dump.log)\r\n"
amber_msg_restore_fail:
    .asciz "amber: restore failed (check restore.log in state dir; snapshot preserved)\n"
amber_msg_pty_fail:
    .asciz "amber: failed to open PTY\n"
amber_msg_spawn_fail:
    .asciz "amber: failed to spawn shell\n"
amber_msg_thawed:
    .asciz "\033[2J\033[Hamber: thawed (press Enter if prompt is blank)\r\n"
amber_msg_freeze_sent:
    .asciz "amber: freeze signal sent\n"
amber_hint_io_uring_needle:
    .asciz "io_uring"
amber_hint_io_uring_msg:
    .asciz "amber: hint: process uses io_uring (unsupported by CRIU)\r\n"
amber_hint_perm_needle:
    .asciz "Permission denied"
amber_hint_perm_msg:
    .asciz "amber: hint: permission denied (try 'sudo setcap cap_checkpoint_restore,cap_sys_ptrace,cap_sys_admin,cap_dac_read_search+eip /usr/bin/criu')\r\n"
amber_hint_seccomp_needle:
    .asciz "suspending seccomp"
amber_hint_seccomp_msg:
    .asciz "amber: hint: CRIU needs cap_sys_admin for seccomp filter (run 'sudo setcap cap_checkpoint_restore,cap_sys_ptrace,cap_sys_admin,cap_dac_read_search+eip /usr/bin/criu')\r\n"

# 4-instruction seccomp BPF filter: return -ENOSYS for io_uring_setup (425)
.align 8
amber_seccomp_filter:
    .short 0x0020
    .byte  0, 0
    .long  0
    .short 0x0015
    .byte  0, 1
    .long  425
    .short 0x0006
    .byte  0, 0
    .long  0x00050026
    .short 0x0006
    .byte  0, 0
    .long  0x7fff0000

.section .bss
.align 8
amber_envp:
    .quad 0
amber_shell_argv:
    .skip 16
amber_io_buf:
    .skip 4096
amber_siginfo_buf:
    .skip 128

.text
.globl _start
_start:
    movq  (%rsp), %rdi
    leaq  8(%rsp), %rsi
    leaq  16(%rsp,%rdi,8), %rdx
    call  amber_main
    movq  %rax, %rdi
    movq  $LINUX_EXIT_GROUP, %rax
    syscall

# rdi = argc, rsi = argv, rdx = envp -> rax = exit code
.globl amber_main
amber_main:
    pushq %r12
    pushq %r13
    movq  %rdi, %r12
    movq  %rsi, %r13
    movq  %rdx, amber_envp(%rip)

    movq  %rdx, %rdi
    call  amber_init_paths

    cmpq  $2, %r12
    jl    .Ldo_run

    movq  8(%r13), %r12

    movq  %r12, %rdi
    leaq  amber_cmd_h(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   .Ldo_help

    movq  %r12, %rdi
    leaq  amber_cmd_help(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   .Ldo_help

    movq  %r12, %rdi
    leaq  amber_cmd_v(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   .Ldo_version

    movq  %r12, %rdi
    leaq  amber_cmd_version(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   .Ldo_version

    movq  %r12, %rdi
    leaq  amber_cmd_status(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   .Ldo_status

    movq  %r12, %rdi
    leaq  amber_cmd_freeze(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   .Ldo_freeze_cmd

    movq  %r12, %rdi
    leaq  amber_cmd_clean(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   .Ldo_clean

    leaq  amber_msg_unknown(%rip), %rdi
    call  std_eprint
    movq  $1, %rax
    jmp   .Lmain_ret

.Ldo_help:
    leaq  amber_help_str(%rip), %rdi
    call  std_print
    xorq  %rax, %rax
    jmp   .Lmain_ret

.Ldo_version:
    leaq  amber_ver_str(%rip), %rdi
    call  std_print
    xorq  %rax, %rax
    jmp   .Lmain_ret

.Ldo_status:
    call  amber_cmd_status_fn
    jmp   .Lmain_ret

.Ldo_freeze_cmd:
    call  amber_cmd_freeze_fn
    jmp   .Lmain_ret

.Ldo_clean:
    call  amber_cmd_clean_fn
    jmp   .Lmain_ret

.Ldo_run:
    call  amber_run

.Lmain_ret:
    popq  %r13
    popq  %r12
    ret

# Returns rax = running amber PID if alive, else 0
.globl amber_get_running_pid
amber_get_running_pid:
    pushq %r12
    leaq  amber_pid_path(%rip), %rdi
    call  amber_read_pid
    testq %rax, %rax
    jz    1f
    movq  %rax, %r12
    movq  $LINUX_KILL, %rax
    movq  %r12, %rdi
    xorq  %rsi, %rsi
    syscall
    testq %rax, %rax
    jnz   1f
    movq  %r12, %rax
    popq  %r12
    ret
1:
    xorq  %rax, %rax
    popq  %r12
    ret

.globl amber_cmd_status_fn
amber_cmd_status_fn:
    call  amber_get_running_pid
    testq %rax, %rax
    jz    1f
    leaq  amber_msg_status_running(%rip), %rdi
    call  std_print
    xorq  %rax, %rax
    ret
1:
    leaq  amber_frozen_path(%rip), %rdi
    call  amber_file_exists
    testq %rax, %rax
    jz    2f
    leaq  amber_msg_status_frozen(%rip), %rdi
    call  std_print
    xorq  %rax, %rax
    ret
2:
    leaq  amber_msg_status_idle(%rip), %rdi
    call  std_print
    xorq  %rax, %rax
    ret

.globl amber_cmd_freeze_fn
amber_cmd_freeze_fn:
    pushq %r12
    pushq %r13
    subq  $24, %rsp

    call  amber_get_running_pid
    testq %rax, %rax
    jz    3f
    movq  %rax, %r12

    # Detect whether 'amber freeze' was invoked from inside the session tree
    leaq  amber_child_pid_path(%rip), %rdi
    call  amber_read_pid
    movq  %rax, %r13
    movq  $LINUX_GETPID, %rax
    syscall
    movq  %rax, %rdi
    movq  %r13, %rsi
    call  amber_is_descendant
    movq  %rax, %r13

    movq  $LINUX_KILL, %rax
    movq  %r12, %rdi
    movq  $AMBER_SIGUSR1, %rsi
    syscall

    # Inside the session: exit immediately so CRIU does not dump /usr/bin/amber
    testq %r13, %r13
    jz    .Lfreeze_wait_ext
    xorq  %rax, %rax
    jmp   4f

.Lfreeze_wait_ext:
    # Outside the session: wait synchronously (up to 10s, 50ms steps) for supervisor to exit
    movq  $200, %r13
1:
    call  amber_get_running_pid
    testq %rax, %rax
    jz    2f

    movq  $0, (%rsp)
    movq  $50000000, 8(%rsp)
    movq  $AMBER_SYS_NANOSLEEP, %rax
    movq  %rsp, %rdi
    xorq  %rsi, %rsi
    syscall

    decq  %r13
    jnz   1b

    leaq  amber_msg_freeze_fail(%rip), %rdi
    call  std_eprint
    movq  $1, %rax
    jmp   4f
2:
    leaq  amber_msg_frozen_ok(%rip), %rdi
    call  std_print
    xorq  %rax, %rax
    jmp   4f
3:
    leaq  amber_msg_not_running(%rip), %rdi
    call  std_eprint
    movq  $1, %rax
4:
    addq  $24, %rsp
    popq  %r13
    popq  %r12
    ret

.globl amber_cmd_clean_fn
amber_cmd_clean_fn:
    call  amber_get_running_pid
    testq %rax, %rax
    jz    1f
    leaq  amber_msg_already_running(%rip), %rdi
    call  std_eprint
    movq  $1, %rax
    ret
1:
    movq  $LINUX_UNLINK, %rax
    leaq  amber_frozen_path(%rip), %rdi
    syscall
    leaq  amber_img_dir(%rip), %rdi
    call  amber_clean_dir
    leaq  amber_msg_cleaned(%rip), %rdi
    call  std_print
    xorq  %rax, %rax
    ret

# rdi = slave_fd, rsi = master_fd, rdx = sig_fd -> rax = child_pid or <0
.globl amber_spawn_shell
amber_spawn_shell:
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq  $24, %rsp

    movq  %rdi, %r12      # slave_fd
    movq  %rsi, %r13      # master_fd
    movq  %rdx, %r14      # sig_fd

    # Resolve $SHELL or fallback to /bin/sh
    movq  amber_envp(%rip), %rdi
    leaq  amber_env_shell(%rip), %rsi
    call  amber_getenv
    testq %rax, %rax
    jz    1f
    cmpb  $0, (%rax)
    jne   2f
1:
    leaq  amber_default_shell(%rip), %rax
2:
    movq  %rax, %r15

    movq  $LINUX_FORK, %rax
    syscall
    cmpq  $0, %rax
    jl    9f
    jnz   9f

    # --- Child process ---
    # Unblock all signals
    movq  $0, (%rsp)
    movq  $AMBER_SYS_RT_SIGPROCMASK, %rax
    movq  $AMBER_SIG_SETMASK, %rdi
    movq  %rsp, %rsi
    xorq  %rdx, %rdx
    movq  $8, %r10
    syscall

    # New session + controlling tty on slave_fd
    movq  $AMBER_SYS_SETSID, %rax
    syscall
    movq  $LINUX_IOCTL, %rax
    movq  %r12, %rdi
    movq  $AMBER_TIOCSCTTY, %rsi
    xorq  %rdx, %rdx
    syscall

    # dup2 slave_fd -> 0, 1, 2
    movq  $LINUX_DUP2, %rax
    movq  %r12, %rdi
    movq  $0, %rsi
    syscall
    movq  $LINUX_DUP2, %rax
    movq  %r12, %rdi
    movq  $1, %rsi
    syscall
    movq  $LINUX_DUP2, %rax
    movq  %r12, %rdi
    movq  $2, %rsi
    syscall

    cmpq  $2, %r12
    jle   3f
    movq  $LINUX_CLOSE, %rax
    movq  %r12, %rdi
    syscall
3:
    movq  $LINUX_CLOSE, %rax
    movq  %r13, %rdi
    syscall
    movq  $LINUX_CLOSE, %rax
    movq  %r14, %rdi
    syscall

    # Set NO_NEW_PRIVS so cap-elevated TUIs (e.g. btop) drop file caps and stay dumpable,
    # and so we can install the io_uring seccomp filter below.
    movq  $AMBER_SYS_PRCTL, %rax
    movq  $AMBER_PR_SET_NO_NEW_PRIVS, %rdi
    movq  $1, %rsi
    xorq  %rdx, %rdx
    xorq  %r10, %r10
    xorq  %r8, %r8
    syscall

    # Install 4-instruction seccomp BPF filter: io_uring_setup (425) -> -ENOSYS
    # so Node.js / libuv / Rust io_uring apps transparently fall back to epoll.
    movw  $4, (%rsp)
    leaq  amber_seccomp_filter(%rip), %rax
    movq  %rax, 8(%rsp)
    movq  $AMBER_SYS_PRCTL, %rax
    movq  $AMBER_PR_SET_SECCOMP, %rdi
    movq  $AMBER_SECCOMP_MODE_FILTER, %rsi
    movq  %rsp, %rdx
    xorq  %r10, %r10
    xorq  %r8, %r8
    syscall

    leaq  amber_shell_argv(%rip), %rsi
    movq  %r15, 0(%rsi)
    movq  $0, 8(%rsi)
    movq  $LINUX_EXECVE, %rax
    movq  %r15, %rdi
    movq  amber_envp(%rip), %rdx
    syscall

    movq  $LINUX_EXIT, %rax
    movq  $127, %rdi
    syscall

9:
    addq  $24, %rsp
    popq  %r15
    popq  %r14
    popq  %r13
    popq  %r12
    ret

# Main supervisor: auto-thaw or spawn shell, proxy PTY, freeze on signal/EOF
.globl amber_run
amber_run:
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    # Stack frame: [0..23]=pollfd[3], [24..31]=sigmask, [32..39]=wait_status, [40..47]=is_manual, [48..63]=timespec
    subq  $64, %rsp

    # Refuse double-running on single slot
    call  amber_get_running_pid
    testq %rax, %rax
    jz    1f
    leaq  amber_msg_already_running(%rip), %rdi
    call  std_eprint
    movq  $1, %rax
    jmp   .Lrun_ret

1:
    # Record supervisor PID
    movq  $LINUX_GETPID, %rax
    syscall
    leaq  amber_pid_path(%rip), %rdi
    movq  %rax, %rsi
    call  amber_write_pid

    # Open PTY pair -> r12 = master_fd, r13 = slave_fd
    call  amber_pty_open
    cmpq  $0, %rax
    jge   2f
    leaq  amber_msg_pty_fail(%rip), %rdi
    call  std_eprint
    movq  $LINUX_UNLINK, %rax
    leaq  amber_pid_path(%rip), %rdi
    syscall
    movq  $1, %rax
    jmp   .Lrun_ret

2:
    movq  %rax, %r12
    movq  %rdx, %r13

    movq  %r12, %rdi
    call  amber_pty_sync_winsize

    # Block SIGHUP(1), SIGQUIT(3), SIGUSR1(10), SIGTERM(15), SIGCHLD(17), SIGWINCH(28)
    # mask = (1<<0)|(1<<2)|(1<<9)|(1<<14)|(1<<16)|(1<<27) = 0x08014205
    movq  $0x08014205, 24(%rsp)
    movq  $AMBER_SYS_RT_SIGPROCMASK, %rax
    movq  $AMBER_SIG_BLOCK, %rdi
    leaq  24(%rsp), %rsi
    xorq  %rdx, %rdx
    movq  $8, %r10
    syscall

    # Open signalfd4(-1, &mask, 8, SFD_NONBLOCK | SFD_CLOEXEC) -> r14
    movq  $AMBER_SYS_SIGNALFD4, %rax
    movq  $-1, %rdi
    leaq  24(%rsp), %rsi
    movq  $8, %rdx
    movq  $(AMBER_SFD_NONBLOCK | AMBER_SFD_CLOEXEC), %r10
    syscall
    movq  %rax, %r14

    # Check whether a frozen snapshot exists
    leaq  amber_frozen_path(%rip), %rdi
    call  amber_file_exists
    testq %rax, %rax
    jz    .Lstart_fresh

    # Auto-thaw via CRIU restore
    movq  %r13, %rdi
    movq  %r12, %rsi
    movq  %r14, %rdx
    movq  amber_envp(%rip), %rcx
    call  amber_criu_restore
    movq  %rax, %r15

    # Parent no longer needs slave_fd
    movq  $LINUX_CLOSE, %rax
    movq  %r13, %rdi
    syscall

    cmpq  $0, %r15
    jg    .Lthaw_ok

    leaq  amber_msg_restore_fail(%rip), %rdi
    call  std_eprint
    leaq  amber_restore_log_path(%rip), %rdi
    call  amber_print_log_hint
    movq  $1, %rbx
    jmp   .Lcleanup_exit

.Lthaw_ok:
    leaq  amber_msg_thawed(%rip), %rdi
    call  std_eprint
    # Jiggle PTY width by -1 col so diff-based TUIs (copilot/Ink, btop, zellij, vim)
    # invalidate their cached framebuffer, then restore real size after 80ms in poll loop.
    movq  %r12, %rdi
    call  amber_pty_jiggle_winsize
    movq  $1, amber_jiggle_pending(%rip)
    jmp   .Lenter_loop

.Lstart_fresh:
    movq  %r13, %rdi
    movq  %r12, %rsi
    movq  %r14, %rdx
    call  amber_spawn_shell
    movq  %rax, %r15

    movq  $LINUX_CLOSE, %rax
    movq  %r13, %rdi
    syscall

    cmpq  $0, %r15
    jg    .Lenter_loop

    leaq  amber_msg_spawn_fail(%rip), %rdi
    call  std_eprint
    movq  $1, %rbx
    jmp   .Lcleanup_exit

.Lenter_loop:
    # Record session root PID so 'amber freeze' can detect in-session invocation
    leaq  amber_child_pid_path(%rip), %rdi
    movq  %r15, %rsi
    call  amber_write_pid

    call  amber_term_enter_raw

    # Initialize pollfd[3]
    # [0] stdin
    movl  $0, 0(%rsp)
    movw  $AMBER_POLLIN, 4(%rsp)
    movw  $0, 6(%rsp)
    # [1] master_fd
    movl  %r12d, 8(%rsp)
    movw  $AMBER_POLLIN, 12(%rsp)
    movw  $0, 14(%rsp)
    # [2] sig_fd
    movl  %r14d, 16(%rsp)
    movw  $AMBER_POLLIN, 20(%rsp)
    movw  $0, 22(%rsp)

.Lpoll_loop:
    movw  $0, 6(%rsp)
    movw  $0, 14(%rsp)
    movw  $0, 22(%rsp)

    movq  $-1, %rdx
    cmpq  $0, amber_jiggle_pending(%rip)
    je    .Ldo_poll
    movq  $80, %rdx
.Ldo_poll:
    movq  $LINUX_POLL, %rax
    movq  %rsp, %rdi
    movq  $3, %rsi
    syscall
    cmpq  $0, %rax
    jg    .Lcheck_pty
    je    .Lpoll_timeout
    cmpq  $-4, %rax
    je    .Lpoll_loop
    jmp   .Ldo_freeze

.Lpoll_timeout:
    cmpq  $0, amber_jiggle_pending(%rip)
    je    .Lpoll_loop
    movq  $0, amber_jiggle_pending(%rip)
    movq  %r12, %rdi
    call  amber_pty_sync_winsize
    jmp   .Lpoll_loop

.Lcheck_pty:
    movzwl 14(%rsp), %eax
    testl $AMBER_POLLIN, %eax
    jz    .Lcheck_pty_hup

    movq  $LINUX_READ, %rax
    movq  %r12, %rdi
    leaq  amber_io_buf(%rip), %rsi
    movq  $4096, %rdx
    syscall
    cmpq  $0, %rax
    jle   .Lnormal_exit

    movq  $LINUX_STDOUT, %rdi
    leaq  amber_io_buf(%rip), %rsi
    movq  %rax, %rdx
    call  std_write_all
    jmp   .Lcheck_stdin

.Lcheck_pty_hup:
    testl $(AMBER_POLLHUP | AMBER_POLLERR), %eax
    jnz   .Lnormal_exit

.Lcheck_stdin:
    movzwl 6(%rsp), %eax
    testl $AMBER_POLLIN, %eax
    jz    .Lcheck_stdin_hup

    movq  $LINUX_READ, %rax
    movq  $LINUX_STDIN, %rdi
    leaq  amber_io_buf(%rip), %rsi
    movq  $4096, %rdx
    syscall
    cmpq  $0, %rax
    jle   .Ldo_freeze

    movq  %r12, %rdi
    leaq  amber_io_buf(%rip), %rsi
    movq  %rax, %rdx
    call  std_write_all
    jmp   .Lcheck_sig

.Lcheck_stdin_hup:
    testl $(AMBER_POLLHUP | AMBER_POLLERR), %eax
    jnz   .Ldo_freeze

.Lcheck_sig:
    movzwl 22(%rsp), %eax
    testl $AMBER_POLLIN, %eax
    jz    .Lpoll_loop

.Lsig_drain:
    movq  $LINUX_READ, %rax
    movq  %r14, %rdi
    leaq  amber_siginfo_buf(%rip), %rsi
    movq  $128, %rdx
    syscall
    cmpq  $128, %rax
    jl    .Lpoll_loop

    movl  amber_siginfo_buf(%rip), %eax
    cmpl  $AMBER_SIGWINCH, %eax
    je    .Lon_winch
    cmpl  $AMBER_SIGCHLD, %eax
    je    .Lon_chld
    cmpl  $AMBER_SIGUSR1, %eax
    je    .Ldo_freeze_manual
    # SIGTERM, SIGHUP, SIGQUIT -> forced freeze
    movq  $0, 40(%rsp)
    jmp   .Ldo_freeze_common

.Lon_winch:
    movq  %r12, %rdi
    call  amber_pty_sync_winsize
    jmp   .Lsig_drain

.Lon_chld:
    movq  $LINUX_WAIT4, %rax
    movq  $-1, %rdi
    leaq  32(%rsp), %rsi
    movq  $AMBER_WNOHANG, %rdx
    xorq  %r10, %r10
    syscall
    jmp   .Lsig_drain

.Ldo_freeze:
    movq  $0, 40(%rsp)
    jmp   .Ldo_freeze_common

.Ldo_freeze_manual:
    movq  $1, 40(%rsp)
    # If SIGUSR1 came from inside the session tree (e.g. 'amber freeze' in the shell),
    # wait until the sender exits and is reaped so CRIU does not capture /usr/bin/amber.
    movl  amber_siginfo_buf+12(%rip), %edi
    movq  %r15, %rsi
    call  amber_is_descendant
    testq %rax, %rax
    jz    .Ldo_freeze_common
    movq  $50, %rbx
.Lwait_sender:
    movq  $LINUX_KILL, %rax
    movl  amber_siginfo_buf+12(%rip), %edi
    xorq  %rsi, %rsi
    syscall
    testq %rax, %rax
    jnz   .Ldo_freeze_common
    movq  $0, 48(%rsp)
    movq  $10000000, 56(%rsp)
    movq  $AMBER_SYS_NANOSLEEP, %rax
    leaq  48(%rsp), %rdi
    xorq  %rsi, %rsi
    syscall
    decq  %rbx
    jnz   .Lwait_sender
    jmp   .Ldo_freeze_common

.Ldo_freeze_common:
    call  amber_term_restore
    movq  %r15, %rdi
    movq  amber_envp(%rip), %rsi
    call  amber_criu_dump
    testq %rax, %rax
    jnz   .Lfreeze_failed
    call  amber_term_reset_screen
    leaq  amber_msg_frozen_ok(%rip), %rdi
    call  std_eprint
    xorq  %rbx, %rbx
    jmp   .Lcleanup_exit

.Lfreeze_failed:
    cmpq  $1, 40(%rsp)
    je    .Lfreeze_failed_keep
    leaq  amber_msg_freeze_fail(%rip), %rdi
    call  std_eprint
    leaq  amber_dump_log_path(%rip), %rdi
    call  amber_print_log_hint
    movq  $1, %rbx
    jmp   .Lcleanup_exit

.Lfreeze_failed_keep:
    leaq  amber_msg_freeze_fail_keep(%rip), %rdi
    call  std_eprint
    leaq  amber_dump_log_path(%rip), %rdi
    call  amber_print_log_hint
    call  amber_term_enter_raw
    jmp   .Lpoll_loop

.Lnormal_exit:
    call  amber_term_restore
    movq  $LINUX_WAIT4, %rax
    movq  $-1, %rdi
    leaq  32(%rsp), %rsi
    movq  $AMBER_WNOHANG, %rdx
    xorq  %r10, %r10
    syscall
    xorq  %rbx, %rbx

.Lcleanup_exit:
    call  amber_term_reset_screen
    movq  $LINUX_CLOSE, %rax
    movq  %r12, %rdi
    syscall
    movq  $LINUX_CLOSE, %rax
    movq  %r14, %rdi
    syscall
    movq  $LINUX_UNLINK, %rax
    leaq  amber_pid_path(%rip), %rdi
    syscall
    movq  $LINUX_UNLINK, %rax
    leaq  amber_child_pid_path(%rip), %rdi
    syscall
    movq  %rbx, %rax

.Lrun_ret:
    addq  $64, %rsp
    popq  %r15
    popq  %r14
    popq  %r13
    popq  %r12
    popq  %rbx
    ret

# rdi = log_path -> reads up to 4095 bytes of log and prints actionable hints if matched
.globl amber_print_log_hint
amber_print_log_hint:
    pushq %r12
    movq  $LINUX_OPEN, %rax
    xorq  %rsi, %rsi
    xorq  %rdx, %rdx
    syscall
    cmpq  $0, %rax
    jl    3f
    movq  %rax, %r12

    movq  $LINUX_READ, %rax
    movq  %r12, %rdi
    leaq  amber_io_buf(%rip), %rsi
    movq  $4095, %rdx
    syscall
    pushq %rax
    movq  $LINUX_CLOSE, %rax
    movq  %r12, %rdi
    syscall
    popq  %rax
    cmpq  $0, %rax
    jle   3f
    leaq  amber_io_buf(%rip), %r8
    movb  $0, (%r8,%rax,1)

    leaq  amber_io_buf(%rip), %rdi
    leaq  amber_hint_io_uring_needle(%rip), %rsi
    call  mem_contains_ci
    testq %rax, %rax
    jz    1f
    leaq  amber_hint_io_uring_msg(%rip), %rdi
    call  std_eprint
1:
    leaq  amber_io_buf(%rip), %rdi
    leaq  amber_hint_perm_needle(%rip), %rsi
    call  mem_contains_ci
    testq %rax, %rax
    jz    2f
    leaq  amber_hint_perm_msg(%rip), %rdi
    call  std_eprint
2:
    leaq  amber_io_buf(%rip), %rdi
    leaq  amber_hint_seccomp_needle(%rip), %rsi
    call  mem_contains_ci
    testq %rax, %rax
    jz    3f
    leaq  amber_hint_seccomp_msg(%rip), %rdi
    call  std_eprint
3:
    popq  %r12
    ret
