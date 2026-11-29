#!/bin/sh
# The real UI (tier 4 only, no phone apps) in a 30x17 tmux window on top of
# the real storage daemon. Both were built by tests/Makefile with their data
# and sockets under $1.
B="$1"
DATA="$B/data"
T="tmux -L bh-ui-test"
rm -rf "$DATA" "$B/bh-storage.sock"
$T kill-server 2>/dev/null

fail=0
check() { if eval "$2" > /dev/null 2>&1; then echo "  ok   $1"; else echo "  FAIL $1"; $T capture-pane -p; fail=1; fi; }
soon() { n=0; until eval "$1" > /dev/null 2>&1; do n=$((n+1)); [ $n -lt 50 ] || return 1; sleep 0.1; done; }
see() { soon "$T capture-pane -p | grep -q \"$1\""; }
# The UI drops a repeat of the same key within 45 ms, so keys are paced.
key() { for k in "$@"; do $T send-keys "$k"; sleep 0.25; done; }
ui() { $T new-session -d -x 30 -y 17 "$B/ui/blackhand-ui 2>> $B/ui.log"; }
storage() { "$B/storage" 2>> "$B/storage.log" & spid=$!; soon "[ -S $B/bh-storage.sock ]"; }

export LANG=C.UTF-8 HOME="$B"
ui
check "storage down: the phone stays locked"   'see "HAND WHITE MODE"'
storage
check "storage up, first boot: unlocked home"  'see "> SETTINGS"'

key e e a                                       # settings > appearance > toggle
check "dark mode on"                           'see "DARK MODE  *ON"'
check "  and saved in appearance.json"         'grep -q "\"night_mode\":true" $DATA/settings/appearance.json'
$T kill-server; ui
key e e
check "dark mode kept after a UI restart"      'see "DARK MODE  *ON"'
# On boot the UI can start before storage answers: it must turn dark once it
# does. 137;109;64 is the selection bar in dimmed amber (250;199;117 light).
$T kill-server; kill $spid; wait $spid 2>/dev/null; ui; sleep 1; storage
check "dark mode applied when storage answers late" 'soon "$T capture-pane -e -p | grep -q \"48;2;137;109;64m\""'

key e s e a                                     # settings > security > hand white
check "lock: HAND WHITE MODE"                  'see "HAND WHITE MODE"'
key q e 1 2 3 4
check "a wrong PIN is refused"                 'see "WRONG PIN"'
key 0 0 0 0
check "0000 unlocks"                           'see "> SETTINGS"'
check "only the PIN's verifier is stored"      'grep -q "\"pin\":\"bhpin2:20000:" $DATA/settings/security.json && ! grep -q "\"pin\":\"0000\"" $DATA/settings/security.json'

key e s e s a 0 0 0 0 s a                       # security > white wipe > PIN > ERASE
check "factory wipe goes home"                 'see "> SETTINGS"'
check "  and storage is back to defaults"      'grep -q "\"night_mode\":false" $DATA/settings/appearance.json && [ -z "$(ls $DATA/content/contacts)" ]'
check "the UI writes nothing past storage"     '[ -z "$(ls $DATA | grep -v -e content -e settings)" ]'

$T kill-server
kill $spid 2>/dev/null; wait $spid 2>/dev/null
[ "$fail" -eq 0 ] && echo "PASS: UI on real storage: fail-closed lock, settings, restart, PIN, wipe"
exit "$fail"
