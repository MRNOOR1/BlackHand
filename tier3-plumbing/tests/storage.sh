#!/bin/sh
# Runs the real storage daemon in $1 (its DATA_DIR and socket were compiled
# to point there) and drives it with the real bh-ipc over its socket.
D="$1"
SOCK="$D/bh-storage.sock"
DATA="$D/data"
rm -rf "$DATA" "$SOCK"
mkdir -m 755 "$DATA"   # as the image creates it
fail=0
check() { if eval "$2" > /dev/null 2>&1; then echo "  ok   $1"; else echo "  FAIL $1"; fail=1; fi; }
ipc() { "$D/bh-ipc" storage "$@"; }
start() {
    "$D/storage" 2>> "$D/storage.log" &
    pid=$!
    n=0; while [ ! -S "$SOCK" ] && [ $n -lt 50 ]; do sleep 0.1; n=$((n+1)); done
}
stop() { kill $pid; wait $pid 2>/dev/null; rm -f "$SOCK"; }

start
check "ping"                         'ipc ping | grep -q pong'
check "contact saved"                'ipc contacts.save "{\"name\":\"Ann\",\"number\":\"+61400000001\"}"'
check "second contact saved"         'ipc contacts.save "{\"name\":\"Bob\",\"number\":\"+61400000002\"}"'
check "a number has one contact"     '! ipc contacts.save "{\"name\":\"X\",\"number\":\"+61400000002\",\"original_number\":\"+61400000001\"}"'
check "contact renamed and renumbered" 'ipc contacts.save "{\"name\":\"Anne\",\"number\":\"+61400000003\",\"original_number\":\"+61400000001\"}"'
check "SMS in and out saved"         'ipc history.add_sms "{\"number\":\"+61400000002\",\"direction\":\"in\",\"body\":\"hi\",\"ts\":100}" && ipc history.add_sms "{\"number\":\"+61400000002\",\"direction\":\"out\",\"body\":\"yo\",\"ts\":101}"'
check "call saved"                   'ipc history.add_call "{\"number\":\"+61400000009\",\"direction\":\"in\",\"outcome\":\"missed\",\"ts\":200}"'
check "bad number refused"           '! ipc history.add_call "{\"number\":\"ab\",\"direction\":\"in\",\"outcome\":\"missed\"}"'
check "draft saved"                  'ipc draft.set "{\"number\":\"+61400000002\",\"body\":\"half a thought\"}"'
check "setting saved"                'ipc settings.set "{\"group\":\"sound\",\"key\":\"ringtone\",\"value\":\"bell.wav\"}"'
check "unknown settings group refused" '! ipc settings.set "{\"group\":\"../x\",\"key\":\"k\",\"value\":1}"'
check "note saved: id 1"             'ipc notes.save "{\"text\":\"shopping\\nmilk, eggs\"}" | grep -q "\"result\":1}"'
check "second note: id 2"            'ipc notes.save "{\"text\":\"call mum\"}" | grep -q "\"result\":2}"'
check "first note edited, same id"   'ipc notes.save "{\"id\":1,\"text\":\"shopping\\nmilk, eggs, tea\"}" | grep -q "\"result\":1}"'
check "empty or unknown note refused" '! ipc notes.save "{\"text\":\"\"}" && ! ipc notes.save "{\"id\":9,\"text\":\"x\"}"'
check "a note over 2000 bytes refused" "ipc notes.save \"{\\\"text\\\":\\\"$(printf '%02001d' 0)\\\"}\" | grep -q 'note too long'"
check "files are owner-only"         '[ -z "$(find "$DATA" -perm /077)" ]'
stop

start   # everything must survive a restart
check "contacts after restart"       'ipc contacts.list | grep -q "\"Anne\",\"number\":\"+61400000003\"" && ipc contacts.list | grep -q Bob'
check "unread thread after restart"  'ipc history.sms_threads | grep -q "\"last_body\":\"yo\".*\"unread\":1"'
check "mark read"                    'ipc history.mark_read "{\"number\":\"+61400000002\"}" && ipc history.sms_threads | grep -q "\"unread\":0"'
check "recent calls"                 'ipc history.calls_recent | grep -q "\"outcome\":\"missed\".*\"number\":\"+61400000009\""'
check "draft after restart"          'ipc draft.get | grep -q "half a thought"'
check "setting after restart"        'ipc settings.get "{\"group\":\"sound\"}" | grep -q bell.wav'
check "notes: last edited first, first line as title" 'ipc notes.list | grep -q "\[{\"id\":1,\"ts\":[0-9]*,\"title\":\"shopping\"},{\"id\":2,"'
check "a whole note"                 'ipc notes.get "{\"id\":1}" | grep -q "milk, eggs, tea"'
check "note deleted"                 'ipc notes.delete "{\"id\":2}" && ! ipc notes.get "{\"id\":2}" && ! ipc notes.list | grep -q "call mum"'
check "params from stdin with -"     'echo "{\"group\":\"sound\"}" | ipc settings.get - | grep -q bell.wav'
check "draft cleared"                'ipc draft.set "{\"number\":\"+61400000002\",\"body\":\"\"}" && ipc draft.get | grep -q "\"result\":{}"'

check "home country set"                     'ipc settings.set "{\"group\":\"connectivity\",\"key\":\"country_iso\",\"value\":\"AU\"}"'
check "national number saved as E.164"       'ipc history.add_call "{\"number\":\"0400 000 020\",\"direction\":\"in\",\"outcome\":\"missed\",\"ts\":300}" && [ -f "$DATA/content/numbers/+61400000020/calls.json" ]'
check "and found again in either form"       'ipc history.calls_list "{\"number\":\"+61400000020\"}" | grep -q missed && ipc history.calls_list "{\"number\":\"0400000020\"}" | grep -q missed'
check "contact numbers normalised too"       'ipc contacts.save "{\"name\":\"Cat\",\"number\":\"0400000021\"}" && ipc contacts.list | grep -q "+61400000021"'

# Long messages and many threads: every reply must still fit one message.
long=$(printf '%01000d' 0)
i=0; while [ $i -lt 40 ]; do ipc history.add_sms "{\"number\":\"+61400000030\",\"direction\":\"in\",\"body\":\"$long\",\"ts\":$((1000+i))}" > /dev/null; i=$((i+1)); done
check "a thread of long SMS still lists, newest kept" 'ipc history.sms_list "{\"number\":\"+61400000030\"}" | grep -q "\"ts\":1039"'
i=0; while [ $i -lt 400 ]; do ipc history.add_sms "{\"number\":\"+614100$(printf %05d $i)\",\"direction\":\"in\",\"body\":\"hello there\",\"ts\":$((2000+i))}" > /dev/null; i=$((i+1)); done
check "400 threads still list, newest first" 'ipc history.sms_threads | grep -q "^{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\[{\"number\":\"+61410000399\""'

printf 'not json' > "$DATA/content/contacts/contacts.json"
check "corrupt file is an error, not empty" '! ipc contacts.list && ipc contacts.list | grep -q unreadable'
check "corrupt file is never overwritten" '! ipc contacts.save "{\"name\":\"C\",\"number\":\"+61400000004\"}" && grep -q "not json" "$DATA/content/contacts/contacts.json"'
mkdir -p "$DATA/media/memos" && touch "$DATA/media/memos/m.wav"   # the audio daemon's
check "wipe removes everything"      'ipc storage.wipe && [ -z "$(find "$DATA/content" "$DATA/settings" "$DATA/media" -type f)" ] && ipc contacts.list | grep -q "\"result\":\[\]"'
stop

[ "$fail" -eq 0 ] && echo "PASS: storage daemon over its socket: contacts, history, draft, notes, settings, restart, corruption, wipe"
exit "$fail"
