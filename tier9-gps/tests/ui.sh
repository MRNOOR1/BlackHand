#!/bin/sh
# GPS in the real UI (30x17 tmux window), on the real storage and modem
# daemons, with tier 8's fake_modem.py as the modem. All built by
# tests/Makefile with their data and sockets under $1.
B="$1"
T="tmux -L bh-gps-test"
$T kill-server 2>/dev/null
rm -rf "$B/data" "$B"/bh-*.sock "$B/gps" "$B/gps_on" "$B/ring" "$B/hangup" "$B/restart"

fail=0
check() { if eval "$2" > /dev/null 2>&1; then echo "  ok   $1"; else echo "  FAIL $1"; $T capture-pane -p; tail -3 "$B/modem.log"; fail=1; fi; }
soon() { n=0; until eval "$1" > /dev/null 2>&1; do n=$((n+1)); [ $n -lt 100 ] || return 1; sleep 0.1; done; }
see() { soon "$T capture-pane -p | grep -q \"$1\""; }
key() { for k in "$@"; do $T send-keys "$k"; sleep 0.25; done; }
modem() { BH_MODEM_PORT="$B/modem-tty" "$B/modem" 2>> "$B/modem.log" & mpid=$!; }
at() { printf '%s\n' "$1" > "$B/gps.new"; mv "$B/gps.new" "$B/gps"; }

export LANG=C.UTF-8 HOME="$B"
python3 "$(dirname "$0")/../../tier8-phone-apps/tests/fake_modem.py" "$B" & fpid=$!
soon "[ -e $B/modem-tty ]"
"$B/storage" 2>> "$B/storage.log" & spid=$!
soon "[ -S $B/bh-storage.sock ]"
modem
soon "\"$B/bh-ipc\" modem status | grep -q '\"present\":true'"
$T new-session -d -x 30 -y 17 "$B/ui/blackhand-ui 2>> $B/ui.log"

echo "GPS"
see "> PHONE"
key 4
check "off at first"                           'see "OFF" && see "\[Turn on\]" && [ ! -e "$B/gps_on" ]'
key a
check "A turns it on: SEARCHING"               'see "SEARCHING 0:0" && see "Go outside" && [ -e "$B/gps_on" ]'
at "3748.000000,S,14457.000000,E,090926,120000.0,10.2,2.0,0"
check "the position"                           'see "HERE" && see " 37.80000 S" && see "144.95000 E" && see "HEIGHT *10 m" && see "SPEED *4 km/h"'
at "4042.767000,N,07400.360000,W,090926,120000.0,-3.0,0.0,"
check "  north and west"                       'see " 40.71278 N" && see " 74.00600 W" && see "HEIGHT *-3 m"'
touch "$B/ring"
check "a call still comes in"                  'see "INCOMING CALL"'
key a
check "  and is answered"                      'see "0:0" && see "EARPIECE"'
touch "$B/hangup"
see "TYPE A NUMBER"; key q 4
check "  then GPS still has the position"      'see "HERE" && see " 40.71278 N"'
rm "$B/gps"
check "no satellites: SEARCHING, where it was" 'see "SEARCHING 0:0[6-9]" && see " 40.71278 N"'
key q
check "home shows it's on"                     'see "GPS *ON"'
touch "$B/restart"; sleep 0.5
check "the modem restarts: GPS is on again"    'soon "[ -e $B/gps_on ]"'
key 4 e
check "E turns it off, and forgets where"      'see "OFF" && [ ! -e "$B/gps_on" ] && ! "$B/bh-ipc" modem status | grep -q "\"lat\""'
key a
soon "[ -e $B/gps_on ]"
kill $mpid; wait $mpid 2>/dev/null
check "the modem daemon gone: it says so"      'see "PHONE UNAVAILABLE"'
modem
check "  back: GPS is off, in the modem too"   'see "OFF" && soon "[ ! -e $B/gps_on ]"'

$T kill-server
kill $fpid $mpid $spid; wait $fpid $mpid $spid 2>/dev/null
[ $fail -eq 0 ] && echo "PASS: GPS: on, off, position, lost satellites, a call meanwhile, a restarted modem and daemon"
exit $fail
