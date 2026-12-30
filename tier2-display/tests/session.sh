#!/bin/sh
# Host regression tests for tier2-display tmux.conf and bh-session (T-022, T-034, T-045):
#   1. tmux.conf lockdown: prefix is None, no prefix/C-b bindings, C-b c / C-b d do not
#      create windows or detach (tested via both send-keys and an attached PTY client).
#   2. bh-session supervision: failing BH_SESSION_CMD restarts with bounded backoff
#      (~1s, ~2s, not spinning), captures stderr to BH_SESSION_LOG, pins 30x17, and
#      terminates cleanly on kill-server.
#   3. bh-session TERM fallback: unknown TERM=xterm-unknown falls back to a valid
#      installed terminfo without crashing tmux.
set -eu

TMUX_CONF=../overlay/etc/tmux.conf
BH_SESSION=../overlay/usr/bin/bh-session
D=$(mktemp -d)
SOCK1="$D/tmux-lock.sock"
SOCK2="$D/bh-backoff.sock"
SOCK3="$D/bh-term.sock"

cleanup() {
    for s in "$SOCK1" "$SOCK2" "$SOCK3"; do
        [ -S "$s" ] && env -u TMUX tmux -S "$s" kill-server 2>/dev/null || true
    done
    rm -rf "$D"
}
trap cleanup EXIT INT TERM

fail=0
check() {
    if eval "$2"; then
        echo "  ok   $1"
    else
        echo "  FAIL $1"
        fail=1
    fi
}

# 1. tmux.conf lockdown (T-022)
env -u TMUX tmux -S "$SOCK1" -f "$TMUX_CONF" new-session -d -s bh \
    "stty raw -echo 2>/dev/null; cat > '$D/pane.out'"

n=0
while [ $n -lt 30 ]; do
    env -u TMUX tmux -S "$SOCK1" has-session -t =bh 2>/dev/null && break
    sleep 0.1
    n=$((n + 1))
done

prefix=$(env -u TMUX tmux -S "$SOCK1" show-options -gv prefix)
prefix_keys=$(env -u TMUX tmux -S "$SOCK1" list-keys -T prefix 2>/dev/null || true)
root_cb=$(env -u TMUX tmux -S "$SOCK1" list-keys -T root 2>/dev/null | grep "C-b" || true)
all_prefix=$(env -u TMUX tmux -S "$SOCK1" list-keys 2>/dev/null | grep "bind-key -T prefix" || true)

check "tmux.conf sets prefix None" '[ "$prefix" = "None" ]'
check "tmux.conf removes all prefix bindings" '[ -z "$prefix_keys" ] && [ -z "$all_prefix" ]'
check "tmux.conf has no C-b root bindings" '[ -z "$root_cb" ]'

env -u TMUX tmux -S "$SOCK1" send-keys -t =bh:0.0 C-b c
env -u TMUX tmux -S "$SOCK1" send-keys -t =bh:0.0 C-b d
sleep 0.2
win_count=$(env -u TMUX tmux -S "$SOCK1" list-windows -t =bh | wc -l | tr -d ' ')
check "send-keys C-b c / C-b d keeps single window and session" \
    '[ "$win_count" -eq 1 ] && env -u TMUX tmux -S "$SOCK1" has-session -t =bh'

# Also attach a real PTY client and type raw Ctrl-b c / Ctrl-b d (\x02c\x02d).
client_res=$(python3 - "$SOCK1" "$D/pane.out" <<'PY'
import fcntl, os, pty, select, struct, subprocess, sys, termios, time

sock, pane_out = sys.argv[1:3]
master, slave = pty.openpty()
fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
env = os.environ.copy()
env.pop("TMUX", None)
env["TERM"] = "xterm-256color"

def setup_ctty():
    os.setsid()
    fcntl.ioctl(slave, termios.TIOCSCTTY, 0)

p = subprocess.Popen(
    ["tmux", "-S", sock, "attach-session", "-t", "=bh"],
    stdin=slave, stdout=slave, stderr=slave,
    env=env, preexec_fn=setup_ctty, close_fds=True,
)
os.close(slave)

def drain(dur):
    end = time.monotonic() + dur
    while time.monotonic() < end:
        r, _, _ = select.select([master], [], [], 0.05)
        if r:
            try:
                os.read(master, 4096)
            except OSError:
                break

attached = False
for _ in range(30):
    drain(0.05)
    out = subprocess.check_output(["tmux", "-S", sock, "list-clients"], env=env, text=True)
    if out.strip():
        attached = True
        break

os.write(master, b"\x02c\x02d")
drain(0.4)

clients = subprocess.check_output(["tmux", "-S", sock, "list-clients"], env=env, text=True).strip().splitlines()
windows = subprocess.check_output(["tmux", "-S", sock, "list-windows", "-t", "=bh"], env=env, text=True).strip().splitlines()
subprocess.run(["tmux", "-S", sock, "detach-client", "-s", "=bh"], env=env, check=False)
rc = p.wait(timeout=5)
subprocess.run(["tmux", "-S", sock, "kill-server"], env=env, check=False)
os.close(master)

with open(pane_out, "rb") as f:
    captured = f.read()

print(f"attached={int(attached)} clients={len(clients)} windows={len(windows)} passthrough={int(b'\x02c\x02d' in captured)} rc={rc}")
PY
)
check "attached PTY client: C-b c/d does not detach or open window ($client_res)" \
    'case "$client_res" in *"attached=1 clients=1 windows=1 passthrough=1 rc=0"*) true ;; *) false ;; esac'
check "tmux lockdown server exited cleanly" '! env -u TMUX tmux -S "$SOCK1" has-session -t =bh 2>/dev/null'

# 2. bh-session bounded backoff and stderr capture (T-034, T-045)
cat > "$D/fail-cmd" <<EOF
#!/bin/sh
date +%s.%N >> "$D/attempts.log"
n=\$(wc -l < "$D/attempts.log" | tr -d ' ')
echo "bh-stub-stderr-\$n" >&2
exit 1
EOF
chmod +x "$D/fail-cmd"

backoff_res=$(python3 - "$BH_SESSION" "$SOCK2" "$D/fail-cmd" "$D/session.log" "$D/attempts.log" <<'PY'
import fcntl, os, pty, select, struct, subprocess, sys, termios, time

bh_session, sock, cmd, logf, attempts = sys.argv[1:6]
master, slave = pty.openpty()
fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
env = os.environ.copy()
env.pop("TMUX", None)
env["TERM"] = "xterm-256color"
env["BH_TMUX_SOCK"] = sock
env["BH_SESSION_CMD"] = cmd
env["BH_SESSION_LOG"] = logf

def setup_ctty():
    os.setsid()
    fcntl.ioctl(slave, termios.TIOCSCTTY, 0)

p = subprocess.Popen(
    ["sh", bh_session],
    stdin=slave, stdout=slave, stderr=slave,
    env=env, preexec_fn=setup_ctty, close_fds=True,
)
os.close(slave)

def drain(dur):
    end = time.monotonic() + dur
    while time.monotonic() < end:
        r, _, _ = select.select([master], [], [], 0.05)
        if r:
            try:
                os.read(master, 4096)
            except OSError:
                break

ts = []
deadline = time.monotonic() + 12.0
while time.monotonic() < deadline:
    drain(0.1)
    if os.path.exists(attempts):
        with open(attempts) as f:
            lines = [ln.strip() for ln in f if ln.strip()]
        if len(lines) >= 3:
            ts = [float(x) for x in lines[:3]]
            break

win_dim = ""
try:
    win_dim = subprocess.check_output(
        ["tmux", "-S", sock, "list-windows", "-t", "=bh", "-F", "#{window_width}x#{window_height}"],
        env=env, text=True,
    ).strip().splitlines()[0]
except Exception:
    pass

subprocess.run(["tmux", "-S", sock, "detach-client", "-s", "=bh"], env=env, check=False)
rc = p.wait(timeout=5)
subprocess.run(["tmux", "-S", sock, "kill-server"], env=env, check=False)
os.close(master)

if len(ts) >= 3:
    dt12 = ts[1] - ts[0]
    dt23 = ts[2] - ts[1]
    print(f"count={len(ts)} dt12={dt12:.2f} dt23={dt23:.2f} dim={win_dim} rc={rc}")
else:
    print(f"count={len(ts)} dim={win_dim} rc={rc}")
PY
)

backoff_ok=$(python3 - "$backoff_res" <<'PY'
import sys
kv = dict(item.split("=", 1) for item in sys.argv[1].split() if "=" in item)
ok = (
    int(kv.get("count", 0)) >= 3
    and 0.7 <= float(kv.get("dt12", -1)) <= 2.2
    and 1.5 <= float(kv.get("dt23", -1)) <= 3.5
    and float(kv.get("dt23", 0)) > float(kv.get("dt12", 0)) + 0.5
    and kv.get("dim") == "30x17"
    and int(kv.get("rc", -1)) == 0
)
print("1" if ok else "0")
PY
)
check "bh-session bounded backoff (1s, 2s), 30x17 window, clean exit ($backoff_res)" '[ "$backoff_ok" = "1" ]'
check "bh-session captures stderr to BH_SESSION_LOG" \
    'grep -q "bh-stub-stderr-1" "$D/session.log" && grep -q "bh-stub-stderr-2" "$D/session.log" && grep -q "bh-stub-stderr-3" "$D/session.log"'

# 3. bh-session unknown TERM=xterm-unknown fallback (T-045)
cat > "$D/ok-cmd" <<'EOF'
#!/bin/sh
echo "ok-cmd-running"
exec sleep 30
EOF
chmod +x "$D/ok-cmd"

term_res=$(python3 - "$BH_SESSION" "$SOCK3" "$D/ok-cmd" "$D/session3.log" <<'PY'
import fcntl, os, pty, select, struct, subprocess, sys, termios, time

bh_session, sock, cmd, logf = sys.argv[1:5]
master, slave = pty.openpty()
fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
env = os.environ.copy()
env.pop("TMUX", None)
env["TERM"] = "xterm-unknown"
env["BH_TMUX_SOCK"] = sock
env["BH_SESSION_CMD"] = cmd
env["BH_SESSION_LOG"] = logf

def setup_ctty():
    os.setsid()
    fcntl.ioctl(slave, termios.TIOCSCTTY, 0)

p = subprocess.Popen(
    ["sh", bh_session],
    stdin=slave, stdout=slave, stderr=slave,
    env=env, preexec_fn=setup_ctty, close_fds=True,
)
os.close(slave)

def drain(dur):
    end = time.monotonic() + dur
    while time.monotonic() < end:
        r, _, _ = select.select([master], [], [], 0.05)
        if r:
            try:
                os.read(master, 4096)
            except OSError:
                break

client_term = ""
deadline = time.monotonic() + 5.0
while time.monotonic() < deadline:
    drain(0.05)
    try:
        out = subprocess.check_output(
            ["tmux", "-S", sock, "list-clients", "-F", "#{client_termname}"],
            env=env, stderr=subprocess.DEVNULL, text=True,
        ).strip()
        if out:
            client_term = out.splitlines()[0].strip()
            break
    except subprocess.CalledProcessError:
        pass
    if p.poll() is not None:
        break

subprocess.run(["tmux", "-S", sock, "detach-client", "-s", "=bh"], env=env, stderr=subprocess.DEVNULL, check=False)
rc = p.wait(timeout=5)
subprocess.run(["tmux", "-S", sock, "kill-server"], env=env, stderr=subprocess.DEVNULL, check=False)
os.close(master)
print(f"term={client_term} rc={rc}")
PY
)
check "bh-session TERM=xterm-unknown falls back to valid terminfo ($term_res)" \
    'case "$term_res" in *"term=tmux-256color rc=0"*|*"term=xterm-256color rc=0"*|*"term=xterm rc=0"*|*"term=vt100 rc=0"*|*"term=linux rc=0"*) true ;; *) false ;; esac'

[ "$fail" -eq 0 ] && echo "PASS: tmux.conf lockdown, bh-session backoff, TERM fallback"
exit "$fail"
