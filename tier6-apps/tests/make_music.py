"""Music for ui.sh: make_music.py <folder>. Silence, of known lengths."""
import os, sys, wave

d = sys.argv[1]
os.makedirs(os.path.join(d, "Rocky"))


def wav(name, secs):
    with wave.open(os.path.join(d, name), "wb") as w:
        w.setparams((1, 2, 8000, 0, "NONE", None))
        w.writeframes(bytes(16000 * secs))


wav("Rocky/1 Gonna Fly Now.wav", 75)
wav("Rocky/2 Going the Distance and the Final Bell.wav", 30)
wav("Rocky/3 Short.wav", 2)
# 383 empty frames of 128 kbit/s MPEG-1 layer III at 44.1 kHz: 10 s, and no header that says so.
with open(os.path.join(d, "Tone.mp3"), "wb") as f:
    f.write((b"\xff\xfb\x90\xc4" + bytes(413)) * 383)
