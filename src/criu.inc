# criu.inc — CRIU dump (freeze) & restore (thaw) orchestration

.ifndef AMBER_CRIU_INC
.equ AMBER_CRIU_INC, 1
.include "gas-macros/stack.inc"
.include "gas-macros/elf.inc"

.include "src/const.inc"
.include "src/state.inc"
.include "src/pty.inc"

# Populate the shared argv buffer and append --unprivileged for non-root callers.
.macro amber_criu_args args:vararg
    leaq  amber_criu_argv(%rip), %r8
    .set  .Lcriu_arg_offset\@, 0
    .irp arg, \args
        leaq  amber_\arg(%rip), %rax
        movq  %rax, .Lcriu_arg_offset\@(%r8)
        .set  .Lcriu_arg_offset\@, .Lcriu_arg_offset\@ + 8
    .endr
    linux_syscall0 $LINUX_GETEUID
    testq %rax, %rax
    jz    1f
    leaq  amber_arg_unpriv(%rip), %rax
    movq  %rax, .Lcriu_arg_offset\@(%r8)
    movq  $0, .Lcriu_arg_offset\@ + 8(%r8)
    jmp   2f
1:
    movq  $0, .Lcriu_arg_offset\@(%r8)
2:
.endm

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
    .asciz "--tcp-close"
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
.gas_comdat amber_criu_dump
.globl amber_criu_dump
amber_criu_dump:
    gas_push r12, r13
    movq  %rdi, %r12
    movq  %rsi, %r13

    # Remove old image files and stale frozen marker before dumping
    amber_unlink amber_frozen_path

    leaq  amber_img_dir(%rip), %rdi
    call  amber_clean_dir

    # Format child_pid
    movq  %r12, %rdi
    leaq  amber_criu_pid_str(%rip), %rsi
    call  mem_u64_to_dec

    amber_criu_args criu_bin, arg_dump, arg_t, criu_pid_str, arg_D, img_dir, arg_W, state_dir, arg_L, plugins_dir, arg_j, arg_l, arg_tcp, arg_ext_unix, arg_o, arg_dump_log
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
    gas_pop r13, r12
    ret

# rdi = slave_fd, rsi = master_fd, rdx = sig_fd, rcx = envp -> rax = restored child_pid (>0) or -1
.gas_comdat amber_criu_restore
.globl amber_criu_restore
amber_criu_restore:
    gas_push r12, r13, r14, r15
    subq  $24, %rsp

    movq  %rdi, %r12      # slave_fd
    movq  %rsi, %r13      # master_fd
    movq  %rdx, %r14      # sig_fd
    movq  %rcx, %r15      # envp

    # Remove stale child.pid
    amber_unlink amber_child_pid_path

    amber_criu_args criu_bin, arg_restore, arg_D, img_dir, arg_W, state_dir, arg_L, plugins_dir, arg_j, arg_l, arg_d, arg_pidfile, child_pid_path, arg_tcp, arg_ext_unix, arg_o, arg_restore_log
    linux_syscall0 $LINUX_FORK
    testq %rax, %rax
    jl    9f
    jnz   5f

    # --- Helper child: attach to slave_fd as controlling tty, execve criu restore ---
    amber_child_tty %r12, %r13, %r14

    movq  $LINUX_EXECVE, %rax
    leaq  amber_criu_bin(%rip), %rdi
    leaq  amber_criu_argv(%rip), %rsi
    movq  %r15, %rdx
    syscall

    linux_syscall1 $LINUX_EXIT, $127

5:
    # Parent: wait4(helper_pid, &status, 0, NULL)
    movl  $0, (%rsp)
    movq  %rax, %rdi
    movq  %rsp, %rsi
    xorq  %rdx, %rdx
    xorq  %r10, %r10
    linux_syscall0 $LINUX_WAIT4
    movl  (%rsp), %eax
    testl $0x7f, %eax
    jnz   9f
    shrl  $8, %eax
    andl  $0xff, %eax
    testl %eax, %eax
    jnz   9f

    # Restore succeeded: clear frozen marker and read restored root PID
    amber_unlink amber_frozen_path

    leaq  amber_child_pid_path(%rip), %rdi
    call  amber_read_pid
    testq %rax, %rax
    jz    9f
    jmp   10f

9:
    movq  $-1, %rax
10:
    addq  $24, %rsp
    gas_pop r15, r14, r13, r12
    ret

.endif
