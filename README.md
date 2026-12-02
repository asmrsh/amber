# amber

Single-slot terminal hibernation capsule written in pure x86_64 GNU Assembly (`asmr`, zero libc), backed by Linux CRIU.

Sit `amber` **above** `zellij` (or any shell/TUI):

- No session management, single state slot (`$XDG_STATE_HOME/amber`, default `~/.local/state/amber`).
- On `SIGTERM` (system shutdown/reboot or `kill`), `SIGHUP` (terminal closed), `SIGQUIT`, `SIGUSR1` (`amber freeze`), or host stdin EOF, `amber` freezes the entire child process tree to disk via CRIU and exits.
- On next boot, nothing auto-starts. Run `amber` whenever you are ready and it automatically thaws the saved process tree right back into your terminal.

## Usage

```sh
amber            # Auto-thaw frozen state if present, otherwise start $SHELL
amber freeze     # Send freeze signal to the running amber capsule
amber status     # Print: running | frozen | idle
amber clean      # Discard saved frozen snapshot
amber -v         # Print version
amber -h         # Print help
```

## CRIU Permissions (Non-Root)

To freeze/thaw without running `amber` as root, grant CRIU the checkpoint/restore capability once:

```sh
sudo setcap cap_checkpoint_restore,cap_sys_ptrace+eip /usr/bin/criu
```

## Build from Source

```sh
asmr sync
asmr build
asff check && asff format --check
```
