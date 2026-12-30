#!/bin/sh
# PHONE, MESSAGES and CONTACTS in the real UI (30x17 tmux window), on the real
# storage and modem daemons, with fake_modem.py as the modem. All built by
# tests/Makefile with their data and sockets under $1.
B="$1"
T="tmux -L bh-phone-test"
rm -rf "$B/data" "$B"/bh-*.sock "$B/ring" "$B/hangup" "$B/sms" "$B/sent" "$B/sms_bad" "$B/sms_bank" \
       "$B/looks" "$B/rings" "$B/deleted" "$B/slow" "$B/sms_fail"
$T kill-server 2>/dev/null

fail=0
check() { if eval "$2" > /dev/null 2>&1; then echo "  ok   $1"; else echo "  FAIL $1"; $T capture-pane -p; fail=1; fi; }
soon() { n=0; until eval "$1" > /dev/null 2>&1; do n=$((n+1)); [ $n -lt 60 ] || return 1; sleep 0.1; done; }
see() { soon "$T capture-pane -p | grep -q \"$1\""; }
gone() { soon "! $T capture-pane -p | grep -q \"$1\""; }
# The UI drops a repeat of the same key within 45 ms, so keys are paced.
key() { for k in "$@"; do $T send-keys "$k"; sleep 0.25; done; }
ipc() { "$B/bh-ipc" storage "$@"; }
recent() { ipc history.calls_recent | grep -q "$1"; }
mum_sms() { echo '{"number":"+61400000000"}' | ipc history.sms_list - | grep -q "$1"; }
contact() { ipc contacts.list | grep -q "$1"; }
calls() { ipc history.calls_recent | grep -o '"ts"' | wc -l; }

export LANG=C.UTF-8 HOME="$B"
python3 "$(dirname "$0")/fake_modem.py" "$B" & fpid=$!
soon "[ -e $B/modem-tty ]"
"$B/storage" 2>> "$B/storage.log" & spid=$!
soon "[ -S $B/bh-storage.sock ]"
BH_MODEM_PORT="$B/modem-tty" "$B/modem" 2>> "$B/modem.log" & mpid=$!
echo '{"name":"Mum","number":"+61400000000"}' | ipc contacts.save - > /dev/null
$T new-session -d -x 30 -y 17 "$B/ui/blackhand-ui 2>> $B/ui.log"

echo "PHONE"
check "PHONE, MESSAGES, CONTACTS lead the home menu" 'see "> PHONE" && see "MESSAGES" && see "CONTACTS"'
check "the status strip shows the modem's signal" 'see "▂▄▆"'
key e
check "the operator and signal show"           'see "TestNet ||||"'
key + 6 1 4 1 2 3 4 5 6 7 9 d 8
check "digits type, D deletes one"             'see "+61412345678_"'
key a
check "A calls: the call is up"                'see "0:0" && see "EARPIECE"'
touch "$B/slow"
check "a slow modem: requests wait their turn, none told busy" \
    '( for i in 1 2 3 4; do echo "{\"level\":3}" | "$B/bh-ipc" modem call.volume - || exit 1; done )'
rm "$B/slow"
key e
check "E: the loudspeaker"                     'see "SPEAKER"'
key q
check "Q: muted"                               'see "MUTED"'
key 5
check "a digit sends a tone"                   'see "║ 5 "'
key d
check "D hangs up: CALL ENDED"                 'see "CALL ENDED"'
check "  then RECENT has it"                   'see "+61412345678 *OUT 0:0"'
check "  and storage keeps it"                 'recent "\"outcome\":\"answered\""'
key e
check "E on a number that isn't a contact: NEW CONTACT with it" 'see "NEW CONTACT" && see "+61412345678"'
key q
check "  Q cancels, to the contacts"           'see "CONTACTS" && see "Mum"'

key q s s s e s e a                             # home > settings > security > hand white
check "locked"                                 'see "HAND WHITE MODE"'
touch "$B/ring"
check "a call comes in over the lock screen"   'see "INCOMING CALL" && see "Mum"'
key a
check "A answers"                              'see "0:0"'
touch "$B/hangup"
check "the far end hangs up: CALL ENDED"       'see "CALL ENDED"'
check "  then the lock screen again"           'see "HAND WHITE MODE"'
touch "$B/ring"
see "INCOMING CALL"
touch "$B/hangup"
check "a call missed while locked"             'see "HAND WHITE MODE" && recent "\"outcome\":\"missed\"" && see "PHONE *1 MISSED"'

key q e 0 0 0 0
check "unlocked: home says 1 MISSED"           'see "PHONE *1 MISSED"'
key 1
check "RECENT: the missed call, by name"       'see "Mum *MISSED" && see "Mum *IN 0:0"'
key q
check "  PHONE open: no longer new"            'see "> SETTINGS" && gone "MISSED"'
key 1
touch "$B/ring"
check "another call rings"                     'see "INCOMING CALL"'
key d
check "D rejects it"                           'see "CALL ENDED" && recent "\"outcome\":\"rejected\""'
check "  RECENT says REJECTED"                 'see "Mum *REJECTED"'
key a
check "A calls the picked recent call back"    'see "0:0" && see "Mum"'
key d
see "RECENT"
before=$(calls)
key s d
check "D on a recent call asks first"          'see "DELETE THIS CALL?"'
key a
check "  A deletes it"                         'gone "REJECTED" && [ $(calls) -eq $((before - 1)) ]'

echo "MESSAGES"
key q
touch "$B/sms_bad"
check "an unreadable SMS is kept after one look" 'soon "[ -s $B/looks ]" && sleep 0.5 && [ ! -e $B/deleted ]'
echo "Running late" > "$B/sms"
check "an SMS arrives: home says 1 NEW"        'see "MESSAGES *1 NEW"'
check "  the unreadable one deleted: a second look agrees" 'grep -qx 1 "$B/deleted"'
check "  storage has it, and the modem none"   'mum_sms "Running late"'
key 2
check "the conversation, unread"               'see "Mum *1 NEW"'
key s
check "  its last message below"               'see "Running late"'
key a
check "A opens it"                             'see "Mum" && see "Running late" && see "Reply"'
key a 4 4
sleep 1.2
key 4 4 4
check "A replies; digits multitap"             'see "hi_"'
key a
check "A sends it, through the modem"          'soon "grep -q . $B/sent" && see "  hi"'
check "  storage keeps it as sent"             'mum_sms "\"direction\":\"out\""'
touch "$B/sms_fail"
key a 4 4 4 a
check "an SMS the modem refuses: NOT SENT, the text back in the draft" \
    'see "NOT SENT" && ipc draft.get | grep -q "\"body\":\"i\""'
rm "$B/sms_fail"
key q
check "Q: the list, nothing unread"            'see "> Mum" && gone "1 NEW"'
key q
check "  nor on home"                          'see "> SETTINGS" && gone "NEW"'

key 2 w a
check "NEW MESSAGE: to whom"                   'see "TO: _" && see "Mum"'
key 0 4 1 2 3 4 5 6 7 8 a
check "  a typed number: typing to it"         'see "0412345678" && see "A SEND"'
key 2 2 q
check "Q keeps the draft"                      'ipc draft.get | grep -q "\"body\":\"b\""'
key s d
check "D on a conversation asks first"         'see "DELETE CONVERSATION?"'
key a
check "  A deletes it"                         'gone "Mum" && ! ipc history.sms_threads | grep -q 6140'

echo "Your code is 1234" > "$B/sms_bank"
key q
check "an SMS from a name"                     'see "MESSAGES *1 NEW"'
key 2 s a
check "  is a conversation, with no reply"     'see "My Bank" && see "Your code is 1234" && gone "Reply"'
key a e
check "  A and E stay there"                   'see "Your code is 1234" && gone "A SEND"'
key d a
check "  D deletes it"                         'see "> NEW MESSAGE" && gone "My Bank"'

echo "CONTACTS"
key q 3
check "CONTACTS lists them"                    'see "NEW CONTACT" && see "Mum"'
key a B o b s 0 4 1 2 5 5 5 0 0 0 a
check "a new contact saved, A to Z"            'see "> Bob" && contact "\"name\":\"Bob\""'
key 6
check "a digit jumps to its letters: 6 to Mum" 'see "> Mum"'
key 2
check "  and 2 back to Bob"                    'see "> Bob"'
key a
check "a contact: CALL, MESSAGE, EDIT, DELETE" 'see "> CALL" && see "DELETE" && see "0412555000"'
key s s a d d d R o b a
check "EDIT renames it"                        'see "> Rob" && contact Rob && ! contact Bob'
key a s s s a
check "DELETE asks first"                      'see "DELETE CONTACT?"'
key a
check "  A deletes it"                         'gone "Rob" && ! contact Rob'
key a s a
check "MESSAGE: typing to the contact"         'see "Mum" && see "A SEND"'
key q q 3 a a
check "CALL: the call is up"                   'see "0:0" && see "Mum"'
key d

echo "SOUND"
see "RECENT"
key q 4 s s e
check "Settings > Sound"                       'see "SILENT *OFF" && see "RINGER *HIGH" && see "MEDIA *-"'
key s a
rm -f "$B/rings"; touch "$B/ring"
check "RINGER LOW: a call rings at the lowest volume" 'see "INCOMING CALL" && soon "grep -q CLDTMF $B/rings" && grep -q "CLVL=1" "$B/rings"'
key a
check "  answered: the call has its own volume" 'see "0:0" && grep -q "CLVL=3" "$B/rings"'
key d
see "RECENT"
key q 4 w a
check "SILENT ON, kept in storage"             'see "SILENT *ON" && echo "{\"group\":\"sound\"}" | ipc settings.get - | grep -q "\"silent\":true"'
rm -f "$B/rings"; touch "$B/ring"
check "  a call comes up without ringing"      'see "INCOMING CALL" && sleep 3.5 && ! grep -q CLDTMF "$B/rings"'
key d

kill $mpid; wait $mpid 2>/dev/null
check "the modem daemon gone: PHONE UNAVAILABLE, no signal" 'see "PHONE UNAVAILABLE" && see "▁▁▁"'

$T kill-server
kill $fpid $spid; wait $fpid $spid 2>/dev/null
[ $fail -eq 0 ] && echo "PASS: PHONE, MESSAGES, CONTACTS: calls, missed-call and unread badges, SMS in and out, drafts, contacts add, edit, delete"
exit $fail
