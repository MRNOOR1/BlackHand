#!/bin/sh
# The real UI (tier 4 only, no phone apps) in a 30x17 tmux window on top of
# the real storage daemon. Both were built by tests/Makefile with their data
# and sockets under $1.
B="$1"
DATA="$B/data"
T="tmux -L bh-ui-test"
rm -rf "$DATA" "$B/bh-storage.sock" "$B/localtime"
$T kill-server 2>/dev/null

fail=0
check() { if eval "$2" > /dev/null 2>&1; then echo "  ok   $1"; else echo "  FAIL $1"; $T capture-pane -p; fail=1; fi; }
soon() { n=0; until eval "$1" > /dev/null 2>&1; do n=$((n+1)); [ $n -lt 50 ] || return 1; sleep 0.1; done; }
gone() { soon "! $T capture-pane -p | grep -q \"$1\""; }
see() { soon "$T capture-pane -p | grep -q \"$1\""; }
# The UI drops a repeat of the same key within 45 ms, so keys are paced.
key() { for k in "$@"; do $T send-keys "$k"; sleep 0.25; done; }
# Right after a kill-server tmux can still be closing, and refuses.
# Its poweroff and reboot are scripts in $B/bin that only leave a note.
ui() { soon '$T new-session -d -x 30 -y 17 "PATH=$B/bin:\$PATH $B/ui/blackhand-ui 2>> $B/ui.log"'; }
storage() { "$B/storage" 2>> "$B/storage.log" & spid=$!; soon "[ -S $B/bh-storage.sock ]"; }

export LANG=C.UTF-8 HOME="$B"
rm -rf "$B/battery" "$B/bin" "$B/power"; mkdir "$B/battery" "$B/bin"
for c in poweroff reboot; do printf '#!/bin/sh\necho %s >> %s\n' $c "$B/power" > "$B/bin/$c"; chmod +x "$B/bin/$c"; done
# The cell's mV, and the mA drawn from it: below zero while charging.
gauge() { echo "$1" > "$B/battery/in1_input"; echo "$2" > "$B/battery/curr1_input"; }
ui
check "no battery gauge: the level is unknown" 'see " ?% ║"'
gauge 3800 750                                  # at rest 3897 mV: 65%
check "storage down: the phone stays locked"   'see "HAND WHITE MODE"'
storage
check "storage up, first boot: unlocked home"  'see "> SETTINGS"'
check "battery right-aligned on row 1"         '$T capture-pane -p | sed -n "2p" | grep -q "^.\{25\}65% ║$"'
# The phone's own readings just before and after the cable came out: one level.
gauge 3902 -1190
check "on the cable: a +, and 3902 mV isn't taken for 66%" 'see " +22% ║"'
gauge 3644 750
check "off the cable: the same level, no +"    'see " 20% ║"'

gauge 3500 750
check "a low battery says so"                  'see "BATTERY LOW 8%" && see " 8% ║"'
gauge 3700 -1190
check "  and stops when the cable goes in"     'gone "BATTERY LOW" && see " +[0-9]% ║"'
gauge 3800 750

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

key e
check "settings main shows Night: ON"          'see "Night: ON"'
key s e a                                       # settings > security > hand white
check "lock: HAND WHITE MODE, and the date"    'see "HAND WHITE MODE" && see "$(date "+%A %-d %B" | tr a-z A-Z)"'
key q
check "Q arms unlock: PRESS E NOW"             'see "PRESS E NOW"'
sleep 2.2
check "exit arm expires after 2s"              'see "Q THEN E TO EXIT"'
key q e
check "PIN prompt shows ---- and [Cancel]"     'see "[-]---" && see "\[Cancel\]"'
key 1 2 3 4
check "a wrong PIN is refused"                 'see "WRONG PIN"'
key 0 0 0 0
check "0000 unlocks"                           'see "> SETTINGS"'
check "only the PIN's verifier is stored"      'grep -q "\"pin\":\"bhpin2:20000:" $DATA/settings/security.json && ! grep -q "\"pin\":\"0000\"" $DATA/settings/security.json'

# Set screen timeout to 15s and verify auto-lock resets UPDATE PIN (step 2) and WIPE CONFIRM.
key e e s a a a a
check "timeout cycled to 15s"                  'see "TIMEOUT.*15s" && grep -q "\"timeout_sec\":15" $DATA/settings/appearance.json'
key q s a s s a                                 # settings > security > update PIN
soon '$T capture-pane -p | grep -q "CURRENT PIN"'
key 0 0 0 0
soon '$T capture-pane -p | grep -q "NEW PIN"'
key 1 2
sleep 16
check "auto-lock engages in UPDATE PIN step 2" 'see "HAND WHITE MODE"'
key q e 0 0 0 0
key e
check "re-entering settings after UPDATE PIN lock lands at root" 'see "APPEARANCE" && see "SECURITY" && ! ($T capture-pane -p | grep -qE "NEW PIN|CURRENT PIN|CONFIRM PIN|WIPE")'

key s e s a 0 0 0 0                             # security > white wipe > PIN -> WIPE CONFIRM
soon '$T capture-pane -p | grep -q "WIPE PRIVATE DATA"'
sleep 16
check "auto-lock engages in WIPE CONFIRM"      'see "HAND WHITE MODE"'
key q e 0 0 0 0
key e
check "re-entering settings after WIPE CONFIRM lock lands at root" 'see "APPEARANCE" && see "SECURITY" && ! ($T capture-pane -p | grep -qE "WIPE PRIVATE DATA|\[A\] YES")'
key s e a                                       # re-lock before corrupt appearance test
soon '$T capture-pane -p | grep -q "HAND WHITE MODE"'

# Corrupt appearance.json must never prevent loading/unlocking security.json.
printf '{corrupt' > "$DATA/settings/appearance.json"
$T kill-server; ui
check "corrupt appearance: starts locked"      'see "HAND WHITE MODE"'
key q e 0 0 0 0
check "corrupt appearance: 0000 still unlocks" 'see "> SETTINGS"'

python3 "$(dirname "$0")/fake_wpa.py" "$B" & wpid=$!
soon "[ -S $B/wpa ]"
known() { soon "grep -q \"$1\" $B/wpa-known"; }
connectivity() { grep -q "$1" "$DATA/settings/connectivity.json"; }
key e s s s e e                                 # settings > connectivity > Wi-Fi
check "Wi-Fi: the network in use first, its address" 'see "WI-FI *ON" && see "10.0.0.5" && see "  Home *CONNECTED"'
check "  the others: signal, open, one it can not join" 'see "Café 2 *||||" && see "Free *OPEN" && see "Modern *CAN"'
key s s a                                       # Café 2: pass.Word1
key 7 2 7 7 7 7
sleep 1.1
key 7 7 7 7
check "a password: digits multitap"            'see "pass_"'
key a
check "  too short"                            'see "8 TO 63 CHARACTERS"'
key 1 1 1 1 a
check "a wrong password asks again, and Home is back" 'see "NOT JOINED. PASSWORD?" && see "1111_" && soon "! grep -q Caf $B/wpa-known"'
key d d d d "*" e 9 e 6 6 6 7 7 7 3 1
check "  the right one, with * and case"       'see "pass.Word1_"'
key a
check "joined: in use, with a new address"     'see "Café 2 *CONNECTED" && see "10.0.0.6"'
check "  kept in storage, not the password itself" 'connectivity "\"436166c3a92032\":\"[0-9a-f]\{64\}\"" && ! connectivity Word1'
kill $wpid; wait $wpid 2>/dev/null; python3 "$(dirname "$0")/fake_wpa.py" "$B" & wpid=$!
check "wpa_supplicant started again: given it back" 'known "xa9 2 [0-9a-f]\{64\}"'
key w w w a
check "off"                                    'see "WI-FI *OFF" && see "ON AGAIN AT A RESTART" && gone "Free"'
key a
check "on again"                               'see "WI-FI *ON" && see "Home *CONNECTED"'
key s s d
check "D forgets it: asks first"               'see "FORGET Café 2?"'
key a
check "  forgotten"                            'soon "! connectivity 436166c3a92032" && soon "! grep -q Caf $B/wpa-known" && see "Café 2 *||||"'
key s a
check "an open network joins without a password" 'see "Free *CONNECTED" && known Free'

zone() { soon "[ \"\$(readlink $B/localtime)\" = /usr/share/zoneinfo/$1 ]" && connectivity "\"timezone\":\"$1\""; }
clock() { soon "$T capture-pane -p | sed -n 2p | grep -q \"\$(TZ=$1 date +%H:%M)\""; }
key q q s e                                     # settings > region
check "region: nothing set, the clock in UTC"  'see "COUNTRY *NOT SET" && see "TIME *NOT SET" && clock UTC'
key a 8 8
check "  8 goes to T, then to U"               'see "> UAE"'
key a
check "a country with one time zone: set too"  'see "COUNTRY *UAE" && see "TIME *Dubai" && zone Asia/Dubai && clock Asia/Dubai'
key a 2 s a
check "one with several asks which"            'see "TIME ZONE" && see "> Lord Howe" && connectivity "\"country_iso\":\"AU\""'
key s s s a
check "  the clock follows"                    'see "TIME *Melbourne" && zone Australia/Melbourne && clock Australia/Melbourne'
$T kill-server; rm "$B/localtime"; ui
check "  and set again at the next start"      'zone Australia/Melbourne && clock Australia/Melbourne'
key e s s s s s e
check "system info: the address and the free space" 'see "VERSION *T" && see "ADDRESS *10.0.0" && see "FREE *[0-9.]* GB" && see "BATTERY *65%"'
key q w w w w w q

key e s e s a 0 0 0 0                           # security > white wipe > PIN
check "wipe confirm clear & lists Notes/media" 'see "Notes, media, calls, SMS" && see "Settings and PIN" && see "\[A\] YES" && see "\[Q\] NO" && ! ($T capture-pane -p | grep -qE "WHITE WIPE|HAND WHITE|UPDATE PIN|OPEN")'
key a                                           # confirm wipe with A
check "factory wipe goes home"                 'see "> SETTINGS"'
check "  and storage is back to defaults"      'grep -q "\"night_mode\":false" $DATA/settings/appearance.json && grep -q "\"timeout_sec\":60" $DATA/settings/appearance.json && [ -z "$(ls $DATA/content/contacts)" ]'
check "  and the region is not set, the clock in UTC" 'soon "[ ! -L $B/localtime ]" && clock UTC && ! connectivity AU'
check "  and the networks joined here are gone" 'soon "! grep -q Free $B/wpa-known" && ! connectivity open'
check "the UI writes nothing past storage"     '[ -z "$(ls $DATA | grep -v -E "^(content|settings)$")" ]'

key e w s s s s s s                             # settings > restart
check "RESTART asks first"                     'see "> RESTART" && key e && see "RESTART?" && [ ! -e $B/power ]'
key a
check "  then restarts"                        'soon "grep -qx reboot $B/power"'
rm "$B/power"; soon "! $T has-session"; ui
key e s s s s s s s e a
check "POWER OFF too"                          'soon "grep -qx poweroff $B/power"'
rm "$B/power"; soon "! $T has-session"; ui

gauge 3150 750; sleep 0.15; gauge 3800 750; sleep 1
check "a dip to empty: still on"               'see "> SETTINGS" && [ ! -e $B/power ]'
gauge 3150 -10; sleep 1
check "empty on the cable: still on"           'see "+0% ║" && [ ! -e $B/power ]'
gauge 3150 750
check "empty, off the cable: the phone powers off" 'soon "grep -qx poweroff $B/power"'

$T kill-server 2>/dev/null
kill $spid $wpid 2>/dev/null; wait $spid $wpid 2>/dev/null
[ "$fail" -eq 0 ] && echo "PASS: UI on real storage: fail-closed lock, settings, restart, PIN, auto-lock, wipe"
exit "$fail"
