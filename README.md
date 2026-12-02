# amber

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

To freeze and thaw without running `amber` as root, grant CRIU the checkpoint/restore capabilities once:

```sh
sudo setcap cap_checkpoint_restore,cap_sys_ptrace+eip /usr/bin/criu
```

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

