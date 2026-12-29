#!/bin/sh
# Tier 6 on-device checks. Runs ON the device: make device-test TIER=6 HOST=<ip>
# Needs no earphones: what plays and records through them is checked by hand.
pass=0 fail=0
check() { d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  ok   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
audio() { bh-ipc audio "$@"; }

echo "tier6-apps"
check "blackhand-audio running"          pidof blackhand-audio
check "blackhand-audio answers"          audio status
check "uinput is there (earphone buttons)" [ -e /dev/uinput ]
check "media folders are owner-only"     sh -c '[ -z "$(ls -ld /data/media/music /data/media/memos | grep -v "^drwx------ ")" ]'

# A second of silence, 8 kHz mono 16-bit, as a track.
T=/data/media/music/zz-device-test.wav
{ printf 'RIFF\244\076\000\000WAVEfmt \020\000\000\000\001\000\001\000\100\037\000\000\200\076\000\000\002\000\020\000data\200\076\000\000'
  head -c 16000 /dev/zero; } > $T
check "music.list lists a new track"     sh -c 'bh-ipc audio music.list | grep -q zz-device-test.wav'
check "a path is refused"                sh -c '! echo "{\"name\":\"../memos/x.wav\"}" | bh-ipc audio music.play -'
check "music.play plays, or says no earphones" sh -c 'echo "{\"name\":\"zz-device-test.wav\"}" | bh-ipc audio music.play - | grep -q "ok\|no earphones"'
audio play_stop >/dev/null
mkdir -p /data/media/music/zz-folder && mv $T /data/media/music/zz-folder/
check "music.list lists a folder"        sh -c 'bh-ipc audio music.list | grep -q "\"zz-folder/\""'
check "music.list lists a folder's tracks" sh -c 'echo "{\"folder\":\"zz-folder\"}" | bh-ipc audio music.list - | grep -q zz-device-test.wav'
check "a path as folder is refused"      sh -c '! echo "{\"folder\":\"../memos\"}" | bh-ipc audio music.list -'
check "status has a track's length"      sh -c 'bh-ipc audio status | grep -q "\"length_ms\":"'
check "play_next answers"                audio play_next
check "a track in a folder plays, or says no earphones" sh -c 'echo "{\"name\":\"zz-device-test.wav\",\"folder\":\"zz-folder\"}" | bh-ipc audio music.play - | grep -q "ok\|no earphones"'
audio play_stop >/dev/null
rm -rf /data/media/music/zz-folder
check "memo.list answers"                audio memo.list
echo '{"volume":30}' | audio volume - >/dev/null
check "volume is set"                    sh -c 'bh-ipc audio status | grep -q "\"volume\":30"'
sleep 5
check "  and kept in storage"           sh -c 'bh-ipc storage settings.get "{\"group\":\"sound\"}" | grep -q "\"media_volume\":30"'
echo '{"volume":50}' | audio volume - >/dev/null

# Notes are storage's; tier 6 is what uses them.
id=$(echo '{"text":"device test"}' | bh-ipc storage notes.save - | sed -n 's/.*"result":\([0-9]*\).*/\1/p')
check "a note is saved"                  [ -n "$id" ]
check "and read back"                    sh -c "echo '{\"id\":$id}' | bh-ipc storage notes.get - | grep -q 'device test'"
check "and deleted"                      sh -c "echo '{\"id\":$id}' | bh-ipc storage notes.delete -"

echo "tier6-apps: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
