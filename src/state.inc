# state.inc — Single-slot state directory, env lookup, pid/marker files, image cleanup

.ifndef AMBER_STATE_INC
.equ AMBER_STATE_INC, 1
.include "gas-macros/stack.inc"
.include "gas-macros/elf.inc"

.include "src/const.inc"

# Remove named state files in order, leaving the last syscall result in %rax.
.macro amber_unlink paths:vararg
    .irp path, \paths
        movq  $LINUX_UNLINK, %rax
        leaq  \path(%rip), %rdi
        syscall
    .endr
.endm

.section .rodata
amber_env_xdg_state:
    .asciz "XDG_STATE_HOME="
amber_env_home:
    .asciz "HOME="
amber_env_shell:
    .asciz "SHELL="
amber_default_shell:
    .asciz "/bin/sh"
amber_fallback_state:
    .asciz "/tmp/amber"
amber_suffix_amber:
    .asciz "/amber"
amber_suffix_local_state:
    .asciz "/.local/state/amber"
amber_suffix_img:
    .asciz "/img"
amber_suffix_plugins:
    .asciz "/plugins"
amber_suffix_frozen:
    .asciz "/frozen"
amber_suffix_amber_pid:
    .asciz "/amber.pid"
amber_suffix_child_pid:
    .asciz "/child.pid"
amber_suffix_dump_log:
    .asciz "/dump.log"
amber_suffix_restore_log:
    .asciz "/restore.log"
amber_dot:
    .asciz "."
amber_dotdot:
    .asciz ".."
amber_proc_prefix:
    .asciz "/proc/"
amber_stat_suffix:
    .asciz "/stat"

.section .bss
.align 8
amber_state_dir:
    .skip AMBER_PATH_MAX
amber_img_dir:
    .skip AMBER_PATH_MAX
amber_plugins_dir:
    .skip AMBER_PATH_MAX
amber_frozen_path:
    .skip AMBER_PATH_MAX
amber_pid_path:
    .skip AMBER_PATH_MAX
amber_child_pid_path:
    .skip AMBER_PATH_MAX
amber_dump_log_path:
    .skip AMBER_PATH_MAX
amber_restore_log_path:
    .skip AMBER_PATH_MAX
amber_dents_buf:
    .skip 8192

# rdi = envp (char **), rsi = prefix ("KEY=") -> rax = value ptr or 0
.gas_comdat amber_getenv
.globl amber_getenv
amber_getenv: # asmr-api: in: rdi, rsi | clobber: rax, rcx, rdx, rsi, rdi, r8, r9, r10, r11 | ret: rax
    jmp   clasm_getenv

# rdi = path -> ensures directory and parents exist (mkdir -p)
.gas_comdat amber_mkdir_p
.globl amber_mkdir_p
amber_mkdir_p:
    gas_push r12, r13
    subq  $AMBER_PATH_MAX, %rsp
    movq  %rdi, %rsi
    movq  %rsp, %rdi
    call  mem_strcpy
    movq  %rsp, %r12
    movq  %rsp, %r13
    cmpb  $'/', (%r13)
    jne   1f
    incq  %r13
1:
    movzbl (%r13), %eax
    testl %eax, %eax
    jz    2f
    cmpl  $'/', %eax
    jne   3f
    movb  $0, (%r13)
    linux_syscall2 $LINUX_MKDIR, %r12, $0700
    movb  $'/', (%r13)
3:
    incq  %r13
    jmp   1b
2:
    linux_syscall2 $LINUX_MKDIR, %r12, $0700
    addq  $AMBER_PATH_MAX, %rsp
    gas_pop r13, r12
    ret

# Continue from the terminator returned by mem_strcpy.
.macro amber_append_suffix suffix
    movq  %rax, %rdi
    leaq  amber_suffix_\suffix(%rip), %rsi
    call  mem_strcpy
.endm

.macro amber_state_path destination, suffix
    leaq  amber_\destination(%rip), %rdi
    leaq  amber_state_dir(%rip), %rsi
    call  mem_strcpy
    amber_append_suffix \suffix
.endm

# Read a nonempty path prefix from envp in %r12.
.macro amber_state_from_env name, suffix, missing
    movq  %r12, %rdi
    leaq  amber_env_\name(%rip), %rsi
    call  amber_getenv
    testq %rax, %rax
    jz    \missing
    cmpb  $0, (%rax)
    je    \missing
    leaq  amber_state_dir(%rip), %rdi
    movq  %rax, %rsi
    call  mem_strcpy
    amber_append_suffix \suffix
.endm

# rdi = envp -> populates amber_*_path globals and creates state & img dirs
.gas_comdat amber_init_paths
.globl amber_init_paths
amber_init_paths:
    gas_push r12
    movq  %rdi, %r12
    amber_state_from_env xdg_state, amber, 1f
    jmp   3f
1:
    amber_state_from_env home, local_state, 2f
    jmp   3f

2:
    leaq  amber_state_dir(%rip), %rdi
    leaq  amber_fallback_state(%rip), %rsi
    call  mem_strcpy

3:
    # Build derived paths
    amber_state_path img_dir, img
    amber_state_path plugins_dir, plugins
    amber_state_path frozen_path, frozen
    amber_state_path pid_path, amber_pid
    amber_state_path child_pid_path, child_pid
    amber_state_path dump_log_path, dump_log
    amber_state_path restore_log_path, restore_log

    # Ensure state_dir, img_dir, and empty plugins_dir exist
    leaq  amber_img_dir(%rip), %rdi
    call  amber_mkdir_p
    leaq  amber_plugins_dir(%rip), %rdi
    call  amber_mkdir_p

    gas_pop r12
    ret

# rdi = path -> rax = 1 if exists (access F_OK == 0), else 0
.gas_comdat amber_file_exists
.globl amber_file_exists
amber_file_exists:
    movq  $LINUX_ACCESS, %rax
    xorq  %rsi, %rsi
    syscall
    testq %rax, %rax
    jz    1f
    xorq  %rax, %rax
    ret
1:
    movq  $1, %rax
    ret

# rdi = path -> creates/truncates empty marker file; rax = 0 on ok, <0 on err
.gas_comdat amber_touch_file
.globl amber_touch_file
amber_touch_file:
    movq  $LINUX_OPEN, %rax
    movq  $(LINUX_O_WRONLY | LINUX_O_CREAT | LINUX_O_TRUNC), %rsi
    movq  $0600, %rdx
    syscall
    testq %rax, %rax
    jl    1f
    movq  %rax, %rdi
    linux_syscall0 $LINUX_CLOSE
    xorq  %rax, %rax
1:
    ret

# rdi = path, rsi = u64 pid -> writes decimal pid\n to file; rax = 0 on ok
.gas_comdat amber_write_pid
.globl amber_write_pid
amber_write_pid:
    gas_push r12, r13
    subq  $32, %rsp
    movq  %rdi, %r12
    movq  %rsi, %rdi
    movq  %rsp, %rsi
    call  mem_u64_to_dec
    movq  %rax, %r13
    movb  $'\n', (%rsp,%r13,1)
    incq  %r13

    linux_syscall3 $LINUX_OPEN, %r12, $(LINUX_O_WRONLY | LINUX_O_CREAT | LINUX_O_TRUNC), $0600
    testq %rax, %rax
    jl    2f
    movq  %rax, %r12
    movq  %r12, %rdi
    movq  %rsp, %rsi
    movq  %r13, %rdx
    call  std_write_all
    linux_syscall1 $LINUX_CLOSE, %r12
    xorq  %rax, %rax
2:
    addq  $32, %rsp
    gas_pop r13, r12
    ret

# rdi = path -> rax = parsed pid (>0) or 0 on error/missing
.gas_comdat amber_read_pid
.globl amber_read_pid
amber_read_pid:
    gas_push r12
    subq  $32, %rsp
    movq  $LINUX_OPEN, %rax
    xorq  %rsi, %rsi
    xorq  %rdx, %rdx
    syscall
    testq %rax, %rax
    jl    2f
    movq  %rax, %r12
    linux_syscall3 $LINUX_READ, %r12, %rsp, $31
    pushq %rax
    linux_syscall1 $LINUX_CLOSE, %r12
    gas_pop rax
    testq %rax, %rax
    jle   2f
    movb  $0, (%rsp,%rax,1)
    movq  %rsp, %rdi
    call  mem_dec_to_u64
    jmp   3f
2:
    xorq  %rax, %rax
3:
    addq  $32, %rsp
    gas_pop r12
    ret

# rdi = dir_path -> unlinks all regular files inside dir_path (skips "." and "..")
.gas_comdat amber_clean_dir
.globl amber_clean_dir
amber_clean_dir:
    gas_push r12, r13, r14, r15

    movq  $LINUX_OPEN, %rax
    movq  $(LINUX_O_RDONLY | LINUX_O_DIRECTORY), %rsi
    xorq  %rdx, %rdx
    syscall
    testq %rax, %rax
    jl    5f
    movq  %rax, %r12

1:
    movq  $LINUX_GETDENTS64, %rax
    movq  %r12, %rdi
    leaq  amber_dents_buf(%rip), %rsi
    movq  $8192, %rdx
    syscall
    testq %rax, %rax
    jle   4f
    movq  %rax, %r13
    xorq  %r14, %r14

2:
    cmpq  %r13, %r14
    jge   1b
    leaq  amber_dents_buf(%rip), %r15
    addq  %r14, %r15
    # linux_dirent64: d_reclen at +16 (u16), d_name at +19
    leaq  19(%r15), %rdi
    leaq  amber_dot(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   3f
    leaq  19(%r15), %rdi
    leaq  amber_dotdot(%rip), %rsi
    call  mem_streq
    testq %rax, %rax
    jnz   3f

    movq  $LINUX_UNLINKAT, %rax
    movq  %r12, %rdi
    leaq  19(%r15), %rsi
    xorq  %rdx, %rdx
    syscall

3:
    movzwq 16(%r15), %rax
    addq  %rax, %r14
    jmp   2b

4:
    linux_syscall1 $LINUX_CLOSE, %r12

5:
    gas_pop r15, r14, r13, r12
    ret

# rdi = pid -> rax = ppid (>0) or 0 on error
.gas_comdat amber_get_ppid
.globl amber_get_ppid
amber_get_ppid:
    gas_push r12, r13
    subq  $328, %rsp
    movq  %rdi, %r12

    # Build "/proc/<pid>/stat" at 0(%rsp)
    movq  %rsp, %rdi
    leaq  amber_proc_prefix(%rip), %rsi
    call  mem_strcpy
    movq  %r12, %rdi
    leaq  6(%rsp), %rsi
    call  mem_u64_to_dec
    leaq  6(%rsp,%rax,1), %rdi
    leaq  amber_stat_suffix(%rip), %rsi
    call  mem_strcpy

    movq  $LINUX_OPEN, %rax
    movq  %rsp, %rdi
    xorq  %rsi, %rsi
    xorq  %rdx, %rdx
    syscall
    testq %rax, %rax
    jl    .Lppid_fail
    movq  %rax, %r13

    movq  $LINUX_READ, %rax
    movq  %r13, %rdi
    leaq  64(%rsp), %rsi
    movq  $255, %rdx
    syscall
    movq  %rax, %r12

    linux_syscall1 $LINUX_CLOSE, %r13

    testq %r12, %r12
    jle   .Lppid_fail
    movb  $0, 64(%rsp,%r12,1)

    # Find last ')' in stat buffer (comm may contain spaces/parens)
    movq  %r12, %rcx
1:
    testq %rcx, %rcx
    jz    .Lppid_fail
    decq  %rcx
    cmpb  $')', 64(%rsp,%rcx,1)
    jne   1b

    # Format after ')': " <state> <ppid> ..." -> ppid starts at index + 4
    addq  $4, %rcx
    cmpq  %r12, %rcx
    jge   .Lppid_fail
    leaq  64(%rsp,%rcx,1), %rdi
    call  mem_dec_to_u64
    jmp   .Lppid_ret

.Lppid_fail:
    xorq  %rax, %rax
.Lppid_ret:
    addq  $328, %rsp
    gas_pop r13, r12
    ret

# rdi = pid, rsi = ancestor_pid -> rax = 1 if pid == ancestor_pid or descends from it, else 0
.gas_comdat amber_is_descendant
.globl amber_is_descendant
amber_is_descendant:
    gas_push r12, r13, r14
    testq %rdi, %rdi
    jz    .Ldesc_no
    testq %rsi, %rsi
    jz    .Ldesc_no
    movq  %rdi, %r12
    movq  %rsi, %r13
    movq  $64, %r14
1:
    cmpq  %r13, %r12
    je    .Ldesc_yes
    cmpq  $1, %r12
    jle   .Ldesc_no
    decq  %r14
    jz    .Ldesc_no
    movq  %r12, %rdi
    call  amber_get_ppid
    testq %rax, %rax
    jz    .Ldesc_no
    movq  %rax, %r12
    jmp   1b
.Ldesc_yes:
    movq  $1, %rax
    jmp   .Ldesc_ret
.Ldesc_no:
    xorq  %rax, %rax
.Ldesc_ret:
    gas_pop r14, r13, r12
    ret

.endif
