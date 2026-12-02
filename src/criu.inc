# criu.inc — CRIU dump (freeze) & restore (thaw) orchestration

.ifndef AMBER_CRIU_INC
.equ AMBER_CRIU_INC, 1

.include "std/syscall.inc"
.include "std/proc.inc"
.include "mem/mem.inc"
.include "src/const.inc"
.include "src/state.inc"

.section .rodata
amber_criu_bin:
    .asciz "/usr/bin/criu"
amber_arg_dump:
    .asciz "dump"
amber_arg_restore:
    .asciz "restore"
amber_arg_t:
    .asciz "-t"
amber_arg_D:
    .asciz "-D"
amber_arg_W:
    .asciz "-W"
amber_arg_L:
    .asciz "-L"
amber_arg_j:
    .asciz "-j"
amber_arg_l:
    .asciz "-l"
amber_arg_d:
    .asciz "-d"
amber_arg_o:
    .asciz "-o"
amber_arg_dump_log:
    .asciz "dump.log"
amber_arg_restore_log:
    .asciz "restore.log"
amber_arg_pidfile:
    .asciz "--pidfile"
amber_arg_tcp:
    .asciz "--tcp-established"
amber_arg_ext_unix:
    .asciz "--ext-unix-sk"
amber_arg_unpriv:
    .asciz "--unprivileged"

.section .bss
.align 8
amber_criu_pid_str:
    .skip 32
amber_criu_argv:
    .skip 192

# rdi = child_pid, rsi = envp -> rax = 0 on success, non-zero on failure
.section .text.amber_criu_dump,"axG",@progbits,amber_criu_dump,comdat
.globl amber_criu_dump
amber_criu_dump:
    pushq %r12
    pushq %r13
    movq  %rdi, %r12
    movq  %rsi, %r13

    # Remove old image files and stale frozen marker before dumping
    movq  $LINUX_UNLINK, %rax
    leaq  amber_frozen_path(%rip), %rdi
    syscall

    leaq  amber_img_dir(%rip), %rdi
    call  amber_clean_dir

    # Format child_pid
    movq  %r12, %rdi
    leaq  amber_criu_pid_str(%rip), %rsi
    call  mem_u64_to_dec

    # Build argv: criu dump -t <pid> -D <img_dir> -W <state_dir> -L /dev/null -j -l --tcp-established --ext-unix-sk -o dump.log [--unprivileged]
    leaq  amber_criu_argv(%rip), %r8
    leaq  amber_criu_bin(%rip), %rax
    movq  %rax, 0(%r8)
    leaq  amber_arg_dump(%rip), %rax
    movq  %rax, 8(%r8)
    leaq  amber_arg_t(%rip), %rax
    movq  %rax, 16(%r8)
    leaq  amber_criu_pid_str(%rip), %rax
    movq  %rax, 24(%r8)
    leaq  amber_arg_D(%rip), %rax
    movq  %rax, 32(%r8)
    leaq  amber_img_dir(%rip), %rax
    movq  %rax, 40(%r8)
    leaq  amber_arg_W(%rip), %rax
    movq  %rax, 48(%r8)
    leaq  amber_state_dir(%rip), %rax
    movq  %rax, 56(%r8)
    leaq  amber_arg_L(%rip), %rax
    movq  %rax, 64(%r8)
    leaq  amber_plugins_dir(%rip), %rax
    movq  %rax, 72(%r8)
    leaq  amber_arg_j(%rip), %rax
    movq  %rax, 80(%r8)
    leaq  amber_arg_l(%rip), %rax
    movq  %rax, 88(%r8)
    leaq  amber_arg_tcp(%rip), %rax
    movq  %rax, 96(%r8)
    leaq  amber_arg_ext_unix(%rip), %rax
    movq  %rax, 104(%r8)
    leaq  amber_arg_o(%rip), %rax
    movq  %rax, 112(%r8)
    leaq  amber_arg_dump_log(%rip), %rax
    movq  %rax, 120(%r8)

    movq  $LINUX_GETEUID, %rax
    syscall
    testq %rax, %rax
    jz    1f
    leaq  amber_arg_unpriv(%rip), %rax
    movq  %rax, 128(%r8)
    movq  $0, 136(%r8)
    jmp   2f
1:
    movq  $0, 128(%r8)
2:
    leaq  amber_criu_bin(%rip), %rdi
    leaq  amber_criu_argv(%rip), %rsi
    movq  %r13, %rdx
    call  std_spawn_wait
    testq %rax, %rax
    jnz   3f

    # Mark snapshot complete
    leaq  amber_frozen_path(%rip), %rdi
    call  amber_touch_file
    xorq  %rax, %rax
3:
    popq  %r13
    popq  %r12
    ret

# rdi = slave_fd, rsi = master_fd, rdx = sig_fd, rcx = envp -> rax = restored child_pid (>0) or -1
.section .text.amber_criu_restore,"axG",@progbits,amber_criu_restore,comdat
.globl amber_criu_restore
amber_criu_restore:
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq  $24, %rsp

    movq  %rdi, %r12      # slave_fd
    movq  %rsi, %r13      # master_fd
    movq  %rdx, %r14      # sig_fd
    movq  %rcx, %r15      # envp

    # Remove stale child.pid
    movq  $LINUX_UNLINK, %rax
    leaq  amber_child_pid_path(%rip), %rdi
    syscall

    # Build argv: criu restore -D <img_dir> -W <state_dir> -L /dev/null -j -l -d --pidfile <child.pid> --tcp-established --ext-unix-sk -o restore.log [--unprivileged]
    leaq  amber_criu_argv(%rip), %r8
    leaq  amber_criu_bin(%rip), %rax
    movq  %rax, 0(%r8)
    leaq  amber_arg_restore(%rip), %rax
    movq  %rax, 8(%r8)
    leaq  amber_arg_D(%rip), %rax
    movq  %rax, 16(%r8)
    leaq  amber_img_dir(%rip), %rax
    movq  %rax, 24(%r8)
    leaq  amber_arg_W(%rip), %rax
    movq  %rax, 32(%r8)
    leaq  amber_state_dir(%rip), %rax
    movq  %rax, 40(%r8)
    leaq  amber_arg_L(%rip), %rax
    movq  %rax, 48(%r8)
    leaq  amber_plugins_dir(%rip), %rax
    movq  %rax, 56(%r8)
    leaq  amber_arg_j(%rip), %rax
    movq  %rax, 64(%r8)
    leaq  amber_arg_l(%rip), %rax
    movq  %rax, 72(%r8)
    leaq  amber_arg_d(%rip), %rax
    movq  %rax, 80(%r8)
    leaq  amber_arg_pidfile(%rip), %rax
    movq  %rax, 88(%r8)
    leaq  amber_child_pid_path(%rip), %rax
    movq  %rax, 96(%r8)
    leaq  amber_arg_tcp(%rip), %rax
    movq  %rax, 104(%r8)
    leaq  amber_arg_ext_unix(%rip), %rax
    movq  %rax, 112(%r8)
    leaq  amber_arg_o(%rip), %rax
    movq  %rax, 120(%r8)
    leaq  amber_arg_restore_log(%rip), %rax
    movq  %rax, 128(%r8)

    movq  $LINUX_GETEUID, %rax
    syscall
    testq %rax, %rax
    jz    1f
    leaq  amber_arg_unpriv(%rip), %rax
    movq  %rax, 136(%r8)
    movq  $0, 144(%r8)
    jmp   2f
1:
    movq  $0, 136(%r8)
2:
    movq  $LINUX_FORK, %rax
    syscall
    cmpq  $0, %rax
    jl    9f
    jnz   5f

    # --- Helper child: attach to slave_fd as controlling tty, execve criu restore ---
    # Unblock all signals
    movq  $0, (%rsp)
    movq  $AMBER_SYS_RT_SIGPROCMASK, %rax
    movq  $AMBER_SIG_SETMASK, %rdi
    movq  %rsp, %rsi
    xorq  %rdx, %rdx
    movq  $8, %r10
    syscall

    # New session + controlling tty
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

    # Close extra fds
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

    movq  $LINUX_EXECVE, %rax
    leaq  amber_criu_bin(%rip), %rdi
    leaq  amber_criu_argv(%rip), %rsi
    movq  %r15, %rdx
    syscall

    movq  $LINUX_EXIT, %rax
    movq  $127, %rdi
    syscall

5:
    # Parent: wait4(helper_pid, &status, 0, NULL)
    movl  $0, (%rsp)
    movq  %rax, %rdi
    movq  %rsp, %rsi
    xorq  %rdx, %rdx
    xorq  %r10, %r10
    movq  $LINUX_WAIT4, %rax
    syscall
    movl  (%rsp), %eax
    testl $0x7f, %eax
    jnz   9f
    shrl  $8, %eax
    andl  $0xff, %eax
    testl %eax, %eax
    jnz   9f

    # Restore succeeded: clear frozen marker and read restored root PID
    movq  $LINUX_UNLINK, %rax
    leaq  amber_frozen_path(%rip), %rdi
    syscall

    leaq  amber_child_pid_path(%rip), %rdi
    call  amber_read_pid
    testq %rax, %rax
    jz    9f
    jmp   10f

9:
    movq  $-1, %rax
10:
    addq  $24, %rsp
    popq  %r15
    popq  %r14
    popq  %r13
    popq  %r12
    ret

.endif
