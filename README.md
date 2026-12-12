# amber

<!-- readmeter:views -->
![README](https://github.com/LIghtJUNction/gh-readmeter/releases/download/portfolio-readmeters/repo-1480020410.gif)![README views (estimated)](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fapi.github.com%2Frepos%2FLIghtJUNction%2Fgh-readmeter%2Freleases%2Fassets%2F872186801&query=%24.download_count&label=README%20%E6%9F%A5%E7%9C%8B%E6%AC%A1%E6%95%B0%EF%BC%88%E4%BC%B0%E7%AE%97%EF%BC%89&style=flat-square&labelColor=24292f&color=087f70)
<!-- /readmeter:views -->

Single-slot terminal hibernation capsule written in pure x86_64 GNU Assembly ([`asmr`](https://github.com/asmrsh/asmr), zero libc, ~28 KB static ELF), backed by Linux [CRIU](https://criu.org).

Sit `amber` **above** `zellij` (or any shell / TUI):

- **Single slot, zero bloat**: no session management — leave all pane/tab complexity to `zellij` inside. State lives in `$XDG_STATE_HOME/amber` (default `~/.local/state/amber`).
- **Auto-freeze on exit/shutdown**: on `SIGTERM` (system shutdown/reboot or `kill`), `SIGHUP` (terminal closed), `SIGQUIT`, `SIGUSR1` (`amber freeze`), or host stdin EOF, `amber` freezes the entire child process tree (memory + open fds + subprocesses) to disk via CRIU and exits cleanly.
- **On-demand auto-thaw**: nothing auto-starts on boot. Run `amber` whenever you are ready and it automatically thaws your exact session right back into your terminal.

## Installation

### Arch Linux (AUR)

```sh
yay -S amber-term
# or
paru -S amber-term
```

### Build from Source

Requires [`asmr`](https://github.com/asmrsh/asmr) and `criu`:

```sh
git clone https://github.com/asmrsh/amber.git
cd amber
asmr sync
asmr build
asff check && asff format --check
```

The static binary is built at `.asmr/build/amber`.

## CRIU Permissions (Non-Root)

To freeze and thaw without running `amber` as root (including capability-elevated TUIs like `btop` and `io_uring`-based runtimes like Node.js / `copilot`), grant CRIU the required capabilities once:

```sh
sudo setcap cap_checkpoint_restore,cap_sys_ptrace,cap_sys_admin,cap_dac_read_search+eip /usr/bin/criu
```

*(How it works: `amber` sets `PR_SET_NO_NEW_PRIVS` and a 4-instruction seccomp BPF filter on its child process tree that returns `ENOSYS` for `io_uring_setup`, so Node.js/libuv/Rust apps transparently fall back to `epoll` without touching any host sysctls. Consequently, `sudo` is disabled inside `amber`.)*

*(Optional)* On Arch Linux, `criu` package upgrades overwrite `/usr/bin/criu` and clear file capabilities. You can persist them with a pacman hook at `/etc/pacman.d/hooks/criu-caps.hook`:

```ini
[Trigger]
Operation = Install
Operation = Upgrade
Type = Package
Target = criu

[Action]
Description = Restoring CRIU capabilities for amber...
When = PostTransaction
Exec = /usr/bin/setcap cap_checkpoint_restore,cap_sys_ptrace+eip /usr/bin/criu
```

## Usage

```sh
amber            # Auto-thaw frozen state if present, otherwise start $SHELL
amber freeze     # Send freeze signal (SIGUSR1) to the running amber capsule
amber status     # Print current slot state: running | frozen | idle
amber clean      # Discard saved frozen snapshot
amber -v         # Print version
amber -h         # Print help
```

## License

MIT

## Documentation

[Project documentation](https://asmrsh.github.io/amber/) is generated from the package manifest and assembly source. Run `asmr docs` to open the same reference locally.
