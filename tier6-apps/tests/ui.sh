#!/bin/sh
# MUSIC and MEMOS in the real UI (30x17 tmux window), on the real storage and
# audio daemons, with fake_earphones.c as the earphones. All built by
# tests/Makefile with their data and sockets under $1.
B="$1"
T="tmux -L bh-apps-test"
$T kill-server 2>/dev/null
rm -rf "$B/data" "$B"/bh-*.sock "$B/gone"

fail=0
check() { if eval "$2" > /dev/null 2>&1; then echo "  ok   $1"; else echo "  FAIL $1"; $T capture-pane -p; tail -3 "$B/audio.log"; fail=1; fi; }
soon() { n=0; until eval "$1" > /dev/null 2>&1; do n=$((n+1)); [ $n -lt 60 ] || return 1; sleep 0.1; done; }
see() { soon "$T capture-pane -p | grep -q \"$1\""; }
gone() { soon "! $T capture-pane -p | grep -q \"$1\""; }
# The UI drops a repeat of the same key within 45 ms, so keys are paced.
key() { for k in "$@"; do $T send-keys "$k"; sleep 0.25; done; }

export LANG=C.UTF-8 HOME="$B"
python3 "$(dirname "$0")/make_music.py" "$B/data/media/music"
"$B/storage" 2>> "$B/storage.log" & spid=$!
soon "[ -S $B/bh-storage.sock ]"
ALSA_CONFIG_PATH="$(cd "$(dirname "$0")" && pwd)/asound.conf" "$B/audio" >> "$B/audio.log" 2>&1 & apid=$!
soon "[ -S $B/bh-audio.sock ]"
$T new-session -d -x 30 -y 17 "$B/ui/blackhand-ui 2>> $B/ui.log"

echo "MUSIC"
see "> NOTES"
key 2
check "folders first, and how many there are"  'see "MUSIC  *2 ║" && see "> Rocky/" && see "  Tone"'
key s a
check "an MP3 plays: its time and length"      'see "NOW PLAYING" && see "Tone" && see "0:0[0-9] .*░ 0:10"'
key q w a s a
check "a track in a folder: which of them"     'see "2 OF 3" && see "2 Going the Distance and *║" && see "the Final Bell" && see "0:0.*0:30"'
key a
check "A pauses"                               'see "PAUSED" && see "\[Play\]"'
at=$($T capture-pane -p | grep -o "0:0[0-9] "); sleep 1.2
check "  the time stands still"                'see "$at"'
key a w
check "W: the track before, playing"           'see "NOW PLAYING" && see "1 OF 3" && see "Gonna Fly Now" && see "1:15"'
sleep 1.5; key w
check "W on the first: from its start"         'see "1 OF 3" && see "0:00 "'
key s s
check "S: the next"                            'see "3 OF 3" && see "Short"'
check "after the last: the list"               'see "Rocky  *3 ║" && gone "PLAYING" && see "\[Play\]"'
key w w w a
see "1 OF 3"
echo '{"volume":30}' | "$B/bh-ipc" audio volume - > /dev/null
check "the volume"                             'see "VOLUME █*░* *30%"'
key q
check "Q: the list, what plays below it"       'see "> 1 Gonna Fly Now *►" && see "║ 1 Gonna Fly Now " && see "0:0.*1:15"'
key q
check "  in another folder too"                'see "> Rocky/" && see "1 Gonna Fly Now" && see "\[Playing\]"'
key e
check "E goes to it"                           'see "NOW PLAYING"'
key d
check "D stops"                                'see "> Rocky/" && gone "Gonna"'
touch "$B/gone"
key s a
check "no earphones: it says so"               'see "NO EARPHONES" && see "MUSIC"'
key q 3 e
check "MEMOS: no microphone either"            'see "NO MEMOS" && see "NO MICROPHONE"'
rm "$B/gone"

echo "MEMOS"
key e
check "E records: the time and the sound"      'see "RECORDING" && see "0:02" && see "█" && see "▄"'
key a
check "A stops: listed, today"                 'see "> TODAY [0-9][0-9]:[0-9][0-9] *0:0[2-4]" && see "MEMOS  *1 ║" && gone "NO EARPHONES"'
key a
check "A plays it, with its time"              'see "► 0:0" && see "0:0.*█.*0:0"'
check "  to its end"                           'gone "►"'
sleep 1; key e; sleep 1; key q 3
check "Q while recording keeps it"             'see "MEMOS  *2 ║"'
key d
check "D asks first"                           'see "DELETE MEMO?"'
key a
check "  A deletes it"                         'see "MEMOS  *1 ║" && [ $(ls $B/data/media/memos | wc -l) = 1 ]'

$T kill-server
kill $apid $spid; wait $apid $spid 2>/dev/null
[ $fail -eq 0 ] && echo "PASS: MUSIC and MEMOS: play, pause, skip, lengths, record, delete, no earphones"
exit $fail
