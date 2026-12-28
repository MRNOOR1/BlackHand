#!/bin/sh
# Runs the real storage daemon in $1 (its DATA_DIR and socket were compiled
# to point there) and drives it with the real bh-ipc over its socket.
D="$1"
SOCK="$D/bh-storage.sock"
DATA="$D/data"
rm -rf "$DATA" "$SOCK"
mkdir -m 755 "$DATA"   # as the image creates it
: > "$DATA/.reserve"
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
check "0-byte .reserve refilled"     '[ "$(wc -c < "$DATA/.reserve")" -eq 262144 ]'
check "contact saved"                'ipc contacts.save "{\"name\":\"Ann\",\"number\":\"+61400000001\"}"'
check "second contact saved"         'ipc contacts.save "{\"name\":\"Bob\",\"number\":\"+61400000002\"}"'
check "a number has one contact"     '! ipc contacts.save "{\"name\":\"X\",\"number\":\"+61400000002\",\"original_number\":\"+61400000001\"}"'
check "contact renamed and renumbered" 'ipc contacts.save "{\"name\":\"Anne\",\"number\":\"+61400000003\",\"original_number\":\"+61400000001\"}"'
check "SMS in and out saved"         'ipc history.add_sms "{\"number\":\"+61400000002\",\"direction\":\"in\",\"body\":\"hi\",\"ts\":100}" && ipc history.add_sms "{\"number\":\"+61400000002\",\"direction\":\"out\",\"body\":\"yo\",\"ts\":101}"'
check "call saved"                   'ipc history.add_call "{\"number\":\"+61400000009\",\"direction\":\"in\",\"outcome\":\"missed\",\"ts\":200}"'
check "bad number refused"           '! ipc history.add_call "{\"number\":\"ab\",\"direction\":\"in\",\"outcome\":\"missed\"}"'
check "draft saved"                  'ipc draft.set "{\"number\":\"+61400000002\",\"body\":\"half a thought\"}"'
check "setting saved"                'ipc settings.set "{\"group\":\"sound\",\"key\":\"ringtone\",\"value\":\"bell.wav\"}"'
check "phone settings group"           'ipc settings.set "{\"group\":\"phone\",\"key\":\"calls_seen\",\"value\":1}" && ipc settings.get "{\"group\":\"phone\"}" | grep -q calls_seen'
check "unknown settings group refused" '! ipc settings.set "{\"group\":\"../x\",\"key\":\"k\",\"value\":1}"'
check "note saved: id 1"             'ipc notes.save "{\"text\":\"shopping\\nmilk, eggs\"}" | grep -q "\"result\":1}"'
check "second note: id 2"            'ipc notes.save "{\"text\":\"call mum\"}" | grep -q "\"result\":2}"'
check "first note edited, same id"   'ipc notes.save "{\"id\":1,\"text\":\"shopping\\nmilk, eggs, tea\"}" | grep -q "\"result\":1}"'
check "empty or unknown note refused" '! ipc notes.save "{\"text\":\"\"}" && ! ipc notes.save "{\"id\":9,\"text\":\"x\"}"'
check "a note over 2000 bytes refused" "ipc notes.save \"{\\\"text\\\":\\\"$(printf '%02001d' 0)\\\"}\" | grep -q 'note too long'"
check "files are owner-only"         '[ -z "$(find "$DATA" -perm /077)" ]'
check "bh-ipc oversized stdin rejected" '! printf "{\"text\":\"%032760d\"}" 0 | ipc notes.save -'
check "oversized SMS body (>4096) rejected" '! ipc history.add_sms "{\"number\":\"+61400000002\",\"direction\":\"in\",\"body\":\"$(printf "%04097d" 0)\"}" && ipc history.add_sms "{\"number\":\"+61400000002\",\"direction\":\"in\",\"body\":\"$(printf "%04097d" 0)\"}" | grep -q "body too long"'
check "negative call ts rejected"    '! ipc history.add_call "{\"number\":\"+61400000009\",\"direction\":\"in\",\"outcome\":\"missed\",\"ts\":-5}" && ipc history.add_call "{\"number\":\"+61400000009\",\"direction\":\"in\",\"outcome\":\"missed\",\"ts\":-5}" | grep -q "invalid timestamp"'
check "settings.set rejects empty key" '! ipc settings.set "{\"group\":\"sound\",\"key\":\"\",\"value\":1}"'
check "notes.save with id:null creates new note" 'ipc notes.save "{\"id\":null,\"text\":\"hello\"}" | grep -q "\"result\":3}" && ipc notes.delete "{\"id\":3}"'
check "add_sms respects boolean read true/false" 'ipc history.add_sms "{\"number\":\"+61400000051\",\"direction\":\"in\",\"body\":\"r1\",\"ts\":150,\"read\":true}" && ipc history.add_sms "{\"number\":\"+61400000052\",\"direction\":\"out\",\"body\":\"r2\",\"ts\":151,\"read\":false}" && ipc history.sms_threads | grep -q "\"number\":\"+61400000051\".*\"unread\":0" && ipc history.sms_threads | grep -q "\"number\":\"+61400000052\".*\"unread\":1"'
check "messages_delete_thread removes empty dir" 'ipc history.messages_delete_thread "{\"number\":\"+61400000051\"}" && [ ! -d "$DATA/content/numbers/+61400000051" ] && ipc history.messages_delete_thread "{\"number\":\"+61400000052\"}" && [ ! -d "$DATA/content/numbers/+61400000052" ]'
check "pre-country_iso national SMS saved" 'ipc history.add_sms "{\"number\":\"0412345678\",\"direction\":\"in\",\"body\":\"pre-iso\",\"ts\":160}" && [ -f "$DATA/content/numbers/0412345678/sms.json" ]'
kill -TERM "$pid"
check "SIGTERM exits cleanly, no .tmp files" 'wait "$pid" && [ -z "$(find "$DATA" -name "*.tmp")" ] && [ ! -S "$SOCK" ]'
rm -f "$SOCK"

start   # everything must survive a restart
check "contacts after restart"       'ipc contacts.list | grep -q "\"Anne\",\"number\":\"+61400000003\"" && ipc contacts.list | grep -q Bob'
check "an SMS from a name is kept under it" 'ipc history.add_sms "{\"number\":\"../My Bank\",\"direction\":\"in\",\"body\":\"code 1\",\"ts\":102}" && ipc history.sms_threads | grep -q "\"number\":\"../My Bank\".*code 1" && ipc history.sms_list "{\"number\":\"../My Bank\"}" | grep -q "code 1" && [ -f "$DATA/content/numbers/@2e2e2f4d792042616e6b/sms.json" ]'
check "  read, deleted; a call or a contact still needs a number" 'ipc history.mark_read "{\"number\":\"../My Bank\"}" && ipc history.messages_delete_thread "{\"number\":\"../My Bank\"}" && ! ipc history.sms_threads | grep -q Bank && ! ipc history.add_call "{\"number\":\"My Bank\",\"direction\":\"in\",\"outcome\":\"missed\"}" && ! ipc contacts.save "{\"name\":\"x\",\"number\":\"My Bank\"}"'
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
check "pre-iso national thread listed after AU" 'ipc history.sms_threads | grep -q "\"number\":\"0412345678\"" && ipc history.sms_list "{\"number\":\"0412345678\"}" | grep -q "pre-iso"'
check "pre-iso national thread mark_read and delete" 'ipc history.mark_read "{\"number\":\"0412345678\"}" && ipc history.sms_threads | grep -q "\"number\":\"0412345678\".*\"unread\":0" && ipc history.messages_delete_thread "{\"number\":\"0412345678\"}" && [ ! -d "$DATA/content/numbers/0412345678" ]'
check "contacts.save rejects invalid numbers (AU)" '! ipc contacts.save "{\"name\":\"B1\",\"number\":\"00\"}" && ! ipc contacts.save "{\"name\":\"B2\",\"number\":\"0\"}" && ! ipc contacts.save "{\"name\":\"B3\",\"number\":\"abc\"}"'
inode_before=$(ls -i "$DATA/content/contacts/contacts.json" | awk '{print $1}')
check "contacts.delete missing leaves file untouched" 'ipc contacts.delete "{\"number\":\"+61499999999\"}" && [ "$(ls -i "$DATA/content/contacts/contacts.json" | awk "{print \$1}")" = "$inode_before" ]'
check "contacts.delete removes contact" 'ipc contacts.delete "{\"number\":\"+61400000003\"}" && ! ipc contacts.list | grep -q Anne'
check "history.calls_delete_entry removes single call" 'ipc history.add_call "{\"number\":\"+61400000080\",\"direction\":\"in\",\"outcome\":\"answered\",\"ts\":800}" && ipc history.add_call "{\"number\":\"+61400000080\",\"direction\":\"in\",\"outcome\":\"missed\",\"ts\":801}" && ipc history.calls_delete_entry "{\"number\":\"+61400000080\",\"ts\":800}" && ! ipc history.calls_list "{\"number\":\"+61400000080\"}" | grep -q "\"ts\":800" && ipc history.calls_list "{\"number\":\"+61400000080\"}" | grep -q "\"ts\":801"'

# Long messages and many threads: every reply must still fit one message.
long=$(printf '%01000d' 0)
i=0; while [ $i -lt 40 ]; do ipc history.add_sms "{\"number\":\"+61400000030\",\"direction\":\"in\",\"body\":\"$long\",\"ts\":$((1000+i))}" > /dev/null; i=$((i+1)); done
check "a thread of long SMS still lists, newest kept" 'ipc history.sms_list "{\"number\":\"+61400000030\"}" | grep -q "\"ts\":1039"'
i=0; while [ $i -lt 400 ]; do ipc history.add_sms "{\"number\":\"+614100$(printf %05d $i)\",\"direction\":\"in\",\"body\":\"hello there\",\"ts\":$((2000+i))}" > /dev/null; i=$((i+1)); done
check "400 threads still list, newest first" 'ipc history.sms_threads | grep -q "^{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\[{\"number\":\"+61410000399\""'
i=0; while [ $i -lt 160 ]; do ipc history.add_call "{\"number\":\"+61400000090\",\"direction\":\"in\",\"outcome\":\"missed\",\"ts\":$((5000+i))}" > /dev/null; i=$((i+1)); done
check "160 calls list via calls_recent under IPC_MAX_MSG" 'ipc history.calls_recent "{\"limit\":160}" | grep -q "\"ts\":5159"'

cp "$DATA/settings/connectivity.json" "$D/connectivity.json.bak"
printf 'not json' > "$DATA/settings/connectivity.json"
check "corrupt connectivity.json rejects add_sms" '! ipc history.add_sms "{\"number\":\"0412345679\",\"direction\":\"in\",\"body\":\"x\",\"ts\":600}" && ipc history.add_sms "{\"number\":\"0412345679\",\"direction\":\"in\",\"body\":\"x\",\"ts\":600}" | grep -q unreadable && [ ! -d "$DATA/content/numbers/0412345679" ]'
mv "$D/connectivity.json.bak" "$DATA/settings/connectivity.json"

printf 'not json' > "$DATA/content/contacts/contacts.json"
check "corrupt file is an error, not empty" '! ipc contacts.list && ipc contacts.list | grep -q unreadable'
check "corrupt file is never overwritten" '! ipc contacts.save "{\"name\":\"C\",\"number\":\"+61400000004\"}" && grep -q "not json" "$DATA/content/contacts/contacts.json"'
: > "$DATA/content/contacts/contacts.json"
check "0-byte contacts.json fails list & save, untouched" '! ipc contacts.list && ! ipc contacts.save "{\"name\":\"C\",\"number\":\"+61400000004\"}" && [ ! -s "$DATA/content/contacts/contacts.json" ]'
rm -f "$DATA/content/contacts/contacts.json" && mkdir "$DATA/content/contacts/contacts.json"
check "dir at contacts.json fails list & save, untouched" '! ipc contacts.list && ! ipc contacts.save "{\"name\":\"C\",\"number\":\"+61400000004\"}" && [ -d "$DATA/content/contacts/contacts.json" ]'
rmdir "$DATA/content/contacts/contacts.json"

mkdir -p "$DATA/media/music/a/b/c" "$DATA/media/memos"
touch "$DATA/media/music/a/b/c/song.mp3" "$DATA/media/memos/m.wav"   # the audio daemon's
check "wipe removes everything and recreates media/music & memos 0700" 'ipc storage.wipe && [ ! -d "$DATA/media/music/a" ] && [ -z "$(find "$DATA/content" "$DATA/settings" "$DATA/media" -type f)" ] && [ -d "$DATA/media/music" ] && [ -d "$DATA/media/memos" ] && [ -z "$(find "$DATA/media" -type d -perm /077)" ] && ipc contacts.list | grep -q "\"result\":\[\]"'

notes_ok=1
i=1; while [ $i -le 100 ]; do
    ipc notes.save "{\"text\":\"note $i\"}" > /dev/null || { notes_ok=0; break; }
    i=$((i+1))
done
check "NOTES_MAX: 100 notes succeed, 101st rejected" '[ "$notes_ok" -eq 1 ] && ! ipc notes.save "{\"text\":\"note 101\"}" && ipc notes.save "{\"text\":\"note 101\"}" | grep -q "too many notes"'
stop

fake_uid=1000
[ "$(id -u)" -eq 1000 ] && fake_uid=1001
BH_TEST_PEER_UID="$fake_uid" start
check "SO_PEERCRED denies storage.wipe for peer uid $fake_uid" '! ipc storage.wipe && ipc storage.wipe | grep -q "permission denied"'
check "SO_PEERCRED denies settings.set(security) for peer uid $fake_uid" '! ipc settings.set "{\"group\":\"security\",\"key\":\"pin\",\"value\":\"1234\"}" && ipc settings.set "{\"group\":\"security\",\"key\":\"pin\",\"value\":\"1234\"}" | grep -q "permission denied"'
check "SO_PEERCRED allows non-security settings.set" 'ipc settings.set "{\"group\":\"sound\",\"key\":\"vol\",\"value\":5}"'
stop
start
check "authorized UID allows settings.set(security) and storage.wipe" 'ipc settings.set "{\"group\":\"security\",\"key\":\"pin\",\"value\":\"1234\"}" && ipc storage.wipe'
stop

[ "$fail" -eq 0 ] && echo "PASS: storage daemon over its socket: contacts, history, draft, notes, settings, restart, corruption, wipe"
exit "$fail"
