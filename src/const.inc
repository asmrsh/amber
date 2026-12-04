# const.inc — Linux x86_64 constants for amber (PTY, termios, signals, poll)

.ifndef AMBER_CONST_INC
.equ AMBER_CONST_INC, 1
.include "gas-macros/equ.inc"
.include "linux/syscall.inc"
.include "linux/fcntl.inc"

# Extra syscalls not in linux/syscall.inc
gas_equ AMBER_, "SYS_RT_SIGPROCMASK, 14", "SYS_NANOSLEEP, 35", "SYS_SETSID, 112", "SYS_PRCTL, 157"
.equ AMBER_SYS_SIGNALFD4,      289

# prctl / seccomp constants
gas_equ AMBER_, "PR_SET_SECCOMP, 22", "PR_SET_NO_NEW_PRIVS, 38", "SECCOMP_MODE_FILTER, 2"

# Signal numbers
gas_equ AMBER_, "SIGHUP, 1", "SIGQUIT, 3", "SIGUSR1, 10", "SIGTERM, 15", "SIGCHLD, 17"
.equ AMBER_SIGWINCH,           28

# rt_sigprocmask how
.equ AMBER_SIG_BLOCK,          0
.equ AMBER_SIG_SETMASK,        2

# signalfd4 flags
.equ AMBER_SFD_NONBLOCK,       0x800
.equ AMBER_SFD_CLOEXEC,        0x80000

# open flags (extra)
.equ AMBER_O_NOCTTY,           0x100
.equ AMBER_O_CLOEXEC,          0x80000

# wait4 options
.equ AMBER_WNOHANG,            1

# poll events
gas_equ AMBER_, "POLLIN, 0x0001", "POLLERR, 0x0008", "POLLHUP, 0x0010"

# ioctl requests (x86_64 Linux)
gas_equ AMBER_, "TCGETS, 0x5401", "TCSETS, 0x5402", "TIOCSCTTY, 0x540E", "TIOCGWINSZ, 0x5413"
gas_equ AMBER_, "TIOCSWINSZ, 0x5414", "TIOCGPGRP, 0x540F", "TIOCGPTN, 0x80045430"
.equ AMBER_TIOCSPTLCK,         0x40045431

# termios raw-mode bitmasks (Linux struct termios: c_iflag[0], c_oflag[4], c_cflag[8], c_lflag[12])
# c_iflag &= ~(IGNBRK|BRKINT|PARMRK|ISTRIP|INLCR|IGNCR|ICRNL|IXON) = ~0x05EB
.equ AMBER_RAW_IFLAG_CLEAR,    0x05EB
# c_oflag &= ~OPOST = ~0x0001
.equ AMBER_RAW_OFLAG_CLEAR,    0x0001
# c_lflag &= ~(ECHO|ECHONL|ICANON|ISIG|IEXTEN) = ~0x804B
.equ AMBER_RAW_LFLAG_CLEAR,    0x804B
# c_cflag &= ~(CSIZE|PARENB) = ~0x0130; c_cflag |= CS8 (0x0030)
.equ AMBER_RAW_CFLAG_CLEAR,    0x0130
.equ AMBER_RAW_CFLAG_CS8,      0x0030

# Path buffer capacity
.equ AMBER_PATH_MAX,           512

.endif
