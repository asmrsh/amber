# state.inc — Single-slot state directory, env lookup, pid/marker files, image cleanup

.ifndef AMBER_STATE_INC
.equ AMBER_STATE_INC, 1

.include "std/syscall.inc"
.include "std/io.inc"
.include "mem/mem.inc"
.include "src/const.inc"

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
.section .text.amber_getenv,"axG",@progbits,amber_getenv,comdat
.globl amber_getenv
amber_getenv:
    pushq %r12
    pushq %r13
    pushq %r14
    movq  %rdi, %r12
    movq  %rsi, %r13
    movq  %r13, %rdi
    call  mem_strlen
    movq  %rax, %r14
1:
    movq  (%r12), %rdi
    testq %rdi, %rdi
    jz    2f
    movq  %r13, %rsi
    call  mem_starts_with
    testq %rax, %rax
    jnz   3f
    addq  $8, %r12
    jmp   1b
3:
    movq  (%r12), %rax
    addq  %r14, %rax
    jmp   4f
2:
    xorq  %rax, %rax
4:
    popq  %r14
    popq  %r13
    popq  %r12
    ret

# rdi = path -> ensures directory and parents exist (mkdir -p)
.section .text.amber_mkdir_p,"axG",@progbits,amber_mkdir_p,comdat
.globl amber_mkdir_p
amber_mkdir_p:
    pushq %r12
    pushq %r13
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
    movq  $LINUX_MKDIR, %rax
    movq  %r12, %rdi
    movq  $0700, %rsi
    syscall
    movb  $'/', (%r13)
3:
    incq  %r13
    jmp   1b
2:
    movq  $LINUX_MKDIR, %rax
    movq  %r12, %rdi
    movq  $0700, %rsi
    syscall
    addq  $AMBER_PATH_MAX, %rsp
    popq  %r13
    popq  %r12
    ret

# rdi = envp -> populates amber_*_path globals and creates state & img dirs
.section .text.amber_init_paths,"axG",@progbits,amber_init_paths,comdat
.globl amber_init_paths
amber_init_paths:
    pushq %r12
    movq  %rdi, %r12

    # Try XDG_STATE_HOME
    movq  %r12, %rdi
    leaq  amber_env_xdg_state(%rip), %rsi
    call  amber_getenv
    testq %rax, %rax
    jz    1f
    cmpb  $0, (%rax)
    je    1f
    leaq  amber_state_dir(%rip), %rdi
    movq  %rax, %rsi
    call  mem_strcpy
    leaq  amber_state_dir(%rip), %rdi
    leaq  amber_suffix_amber(%rip), %rsi
    call  mem_strcat
    jmp   3f

1:
    # Try HOME
    movq  %r12, %rdi
    leaq  amber_env_home(%rip), %rsi
    call  amber_getenv
    testq %rax, %rax
    jz    2f
    cmpb  $0, (%rax)
    je    2f
    leaq  amber_state_dir(%rip), %rdi
    movq  %rax, %rsi
    call  mem_strcpy
    leaq  amber_state_dir(%rip), %rdi
    leaq  amber_suffix_local_state(%rip), %rsi
    call  mem_strcat
    jmp   3f

2:
    leaq  amber_state_dir(%rip), %rdi
    leaq  amber_fallback_state(%rip), %rsi
    call  mem_strcpy

3:
    # Build derived paths
    leaq  amber_img_dir(%rip), %rdi
    leaq  amber_state_dir(%rip), %rsi
    call  mem_strcpy
    leaq  amber_img_dir(%rip), %rdi
    leaq  amber_suffix_img(%rip), %rsi
    call  mem_strcat

    leaq  amber_plugins_dir(%rip), %rdi
    leaq  amber_state_dir(%rip), %rsi
    call  mem_strcpy
    leaq  amber_plugins_dir(%rip), %rdi
    leaq  amber_suffix_plugins(%rip), %rsi
    call  mem_strcat

    leaq  amber_frozen_path(%rip), %rdi
    leaq  amber_state_dir(%rip), %rsi
    call  mem_strcpy
    leaq  amber_frozen_path(%rip), %rdi
    leaq  amber_suffix_frozen(%rip), %rsi
    call  mem_strcat

    leaq  amber_pid_path(%rip), %rdi
    leaq  amber_state_dir(%rip), %rsi
    call  mem_strcpy
    leaq  amber_pid_path(%rip), %rdi
    leaq  amber_suffix_amber_pid(%rip), %rsi
    call  mem_strcat

    leaq  amber_child_pid_path(%rip), %rdi
    leaq  amber_state_dir(%rip), %rsi
    call  mem_strcpy
    leaq  amber_child_pid_path(%rip), %rdi
    leaq  amber_suffix_child_pid(%rip), %rsi
    call  mem_strcat

    leaq  amber_dump_log_path(%rip), %rdi
    leaq  amber_state_dir(%rip), %rsi
    call  mem_strcpy
    leaq  amber_dump_log_path(%rip), %rdi
    leaq  amber_suffix_dump_log(%rip), %rsi
    call  mem_strcat

    leaq  amber_restore_log_path(%rip), %rdi
    leaq  amber_state_dir(%rip), %rsi
    call  mem_strcpy
    leaq  amber_restore_log_path(%rip), %rdi
    leaq  amber_suffix_restore_log(%rip), %rsi
    call  mem_strcat

    # Ensure state_dir, img_dir, and empty plugins_dir exist
    leaq  amber_img_dir(%rip), %rdi
    call  amber_mkdir_p
    leaq  amber_plugins_dir(%rip), %rdi
    call  amber_mkdir_p

    popq  %r12
    ret

# rdi = path -> rax = 1 if exists (access F_OK == 0), else 0
.section .text.amber_file_exists,"axG",@progbits,amber_file_exists,comdat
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
.section .text.amber_touch_file,"axG",@progbits,amber_touch_file,comdat
.globl amber_touch_file
amber_touch_file:
    movq  $LINUX_OPEN, %rax
    movq  $(LINUX_O_WRONLY | LINUX_O_CREAT | LINUX_O_TRUNC), %rsi
    movq  $0600, %rdx
    syscall
    cmpq  $0, %rax
    jl    1f
    movq  %rax, %rdi
    movq  $LINUX_CLOSE, %rax
    syscall
    xorq  %rax, %rax
1:
    ret

# rdi = path, rsi = u64 pid -> writes decimal pid\n to file; rax = 0 on ok
.section .text.amber_write_pid,"axG",@progbits,amber_write_pid,comdat
.globl amber_write_pid
amber_write_pid:
    pushq %r12
    pushq %r13
    subq  $32, %rsp
    movq  %rdi, %r12
    movq  %rsi, %rdi
    movq  %rsp, %rsi
    call  mem_u64_to_dec
    movq  %rax, %r13
    movb  $'\n', (%rsp,%r13,1)
    incq  %r13

    movq  $LINUX_OPEN, %rax
    movq  %r12, %rdi
    movq  $(LINUX_O_WRONLY | LINUX_O_CREAT | LINUX_O_TRUNC), %rsi
    movq  $0600, %rdx
    syscall
    cmpq  $0, %rax
    jl    2f
    movq  %rax, %r12
    movq  %r12, %rdi
    movq  %rsp, %rsi
    movq  %r13, %rdx
    call  std_write_all
    movq  $LINUX_CLOSE, %rax
    movq  %r12, %rdi
    syscall
    xorq  %rax, %rax
2:
    addq  $32, %rsp
    popq  %r13
    popq  %r12
    ret

# rdi = path -> rax = parsed pid (>0) or 0 on error/missing
.section .text.amber_read_pid,"axG",@progbits,amber_read_pid,comdat
.globl amber_read_pid
amber_read_pid:
    pushq %r12
    subq  $32, %rsp
    movq  $LINUX_OPEN, %rax
    xorq  %rsi, %rsi
    xorq  %rdx, %rdx
    syscall
    cmpq  $0, %rax
    jl    2f
    movq  %rax, %r12
    movq  $LINUX_READ, %rax
    movq  %r12, %rdi
    movq  %rsp, %rsi
    movq  $31, %rdx
    syscall
    pushq %rax
    movq  $LINUX_CLOSE, %rax
    movq  %r12, %rdi
    syscall
    popq  %rax
    cmpq  $0, %rax
    jle   2f
    movb  $0, (%rsp,%rax,1)
    movq  %rsp, %rdi
    call  mem_dec_to_u64
    jmp   3f
2:
    xorq  %rax, %rax
3:
    addq  $32, %rsp
    popq  %r12
    ret

# rdi = dir_path -> unlinks all regular files inside dir_path (skips "." and "..")
.section .text.amber_clean_dir,"axG",@progbits,amber_clean_dir,comdat
.globl amber_clean_dir
amber_clean_dir:
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    movq  $LINUX_OPEN, %rax
    movq  $(LINUX_O_RDONLY | LINUX_O_DIRECTORY), %rsi
    xorq  %rdx, %rdx
    syscall
    cmpq  $0, %rax
    jl    5f
    movq  %rax, %r12

1:
    movq  $LINUX_GETDENTS64, %rax
    movq  %r12, %rdi
    leaq  amber_dents_buf(%rip), %rsi
    movq  $8192, %rdx
    syscall
    cmpq  $0, %rax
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
    movq  $LINUX_CLOSE, %rax
    movq  %r12, %rdi
    syscall

5:
    popq  %r15
    popq  %r14
    popq  %r13
    popq  %r12
    ret

# rdi = pid -> rax = ppid (>0) or 0 on error
.section .text.amber_get_ppid,"axG",@progbits,amber_get_ppid,comdat
.globl amber_get_ppid
amber_get_ppid:
    pushq %r12
    pushq %r13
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
    cmpq  $0, %rax
    jl    .Lppid_fail
    movq  %rax, %r13

    movq  $LINUX_READ, %rax
    movq  %r13, %rdi
    leaq  64(%rsp), %rsi
    movq  $255, %rdx
    syscall
    movq  %rax, %r12

    movq  $LINUX_CLOSE, %rax
    movq  %r13, %rdi
    syscall

    cmpq  $0, %r12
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
    popq  %r13
    popq  %r12
    ret

# rdi = pid, rsi = ancestor_pid -> rax = 1 if pid == ancestor_pid or descends from it, else 0
.section .text.amber_is_descendant,"axG",@progbits,amber_is_descendant,comdat
.globl amber_is_descendant
amber_is_descendant:
    pushq %r12
    pushq %r13
    pushq %r14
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
    popq  %r14
    popq  %r13
    popq  %r12
    ret

.endif
