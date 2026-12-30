"""A SIM7600 stand-in on a pseudo-terminal, for ui.sh: just the AT commands
blackhand-modem sends for calls and SMS. Usage: fake_modem.py <dir>. The port
is <dir>/modem-tty. Touching <dir>/ring makes a call come in from
+61400000000; touching <dir>/hangup ends the call from the far end; writing
text to <dir>/sms makes it arrive as an SMS from that number, and to
<dir>/sms_bank as one from "My Bank"; touching
<dir>/sms_bad makes one arrive that can't be read. Each SMS sent is appended
to <dir>/sent as its PDU, each ring and volume to <dir>/rings, each look at the SMS memory to <dir>/looks, each
deleted index to <dir>/deleted. While <dir>/slow exists every answer takes
0.6 s; while <dir>/sms_fail exists every SMS is refused. <dir>/gps holds the
position AT+CGPSINFO gives, <dir>/gps_on exists while GPS runs, and touching
<dir>/restart restarts the modem."""
import os, select, sys, time

d = sys.argv[1]
master, slave = os.openpty()
link = os.path.join(d, "modem-tty")
if os.path.lexists(link):
    os.unlink(link)
os.symlink(os.ttyname(slave), link)

call = None   # [direction 0 out / 1 in, state 0 active / 3 alerting / 4 incoming, number]
memory = {}   # SMS memory: index -> PDU hex
cmgs = None   # the length AT+CMGS gave, while its PDU is being typed


def pack7(text):
    """GSM 7-bit, plain ASCII letters only."""
    bits = nbits = 0
    out = b""
    for c in text.encode():
        bits |= (c & 0x7F) << nbits
        nbits += 7
        while nbits >= 8:
            out += bytes([bits & 0xFF])
            bits >>= 8
            nbits -= 8
    if nbits:
        out += bytes([bits])
    return out.hex().upper()


def deliver_pdu(text, sender="0B911604000000F0"):   # +61400000000
    return "0004%s0000622102900351%02X%02X%s" % (sender, 0x40, len(text), pack7(text))


def send(*lines):
    os.write(master, b"".join(b"\r\n" + l.encode() + b"\r\n" for l in lines))


def trigger(name):
    path = os.path.join(d, name)
    if os.path.exists(path):
        os.unlink(path)
        return True
    return False


def note(name, text):
    with open(os.path.join(d, name), "a") as f:
        f.write(text + "\n")


def gps(on=None):
    path = os.path.join(d, "gps_on")
    if on is not None:
        open(path, "w").close() if on else os.unlink(path)
    return os.path.exists(path)


def answer(cmd):
    global call
    if os.path.exists(os.path.join(d, "slow")):
        time.sleep(0.6)
    if cmd.startswith(("AT+CLVL=", "AT+CLDTMF=10")):
        note("rings", cmd)
    if cmd == "AT+CPIN?":
        return ["+CPIN: READY", "OK"]
    if cmd == "AT+CSQ":
        return ["+CSQ: 20,99", "OK"]
    if cmd == "AT+CREG?":
        return ["+CREG: 0,1", "OK"]
    if cmd == "AT+COPS?":
        return ['+COPS: 0,0,"TestNet",7', "OK"]
    if cmd == "AT+CLCC":
        return (['+CLCC: 1,%d,%d,0,0,"%s",145' % tuple(call)] if call else []) + ["OK"]
    if cmd in ("AT+CGPS=1", "AT+CGPS=0"):   # refused when it already is
        on = cmd[-1] == "1"
        return ["OK" if gps() != on and gps(on) == on else "ERROR"]
    if cmd == "AT+CGPS?":
        return ["+CGPS: %d,1" % gps(), "OK"]
    if cmd == "AT+CGPSINFO":
        path = os.path.join(d, "gps")
        at = open(path).read().strip() if gps() and os.path.exists(path) else ",,,,,,,,"
        return ["+CGPSINFO: " + at, "OK"]
    if cmd.startswith("ATD"):
        if call:
            return ["ERROR"]
        call = [0, 0, cmd[3:].rstrip(";")]
        return ["OK"]
    if cmd == "ATA":
        if not call or call[1] != 4:
            return ["NO CARRIER"]
        call[1] = 0
        return ["OK"]
    if cmd == "AT+CHUP":
        call = None
        return ["OK"]
    if cmd == "AT+CMGL=4":
        note("looks", "CMGL")
        lines = []
        for i, pdu in sorted(memory.items()):
            lines += ["+CMGL: %d,0,,%d" % (i, len(pdu) // 2 - 1), pdu]
        return lines + ["OK"]
    if cmd.startswith("AT+CMGD="):
        memory.pop(int(cmd[8:]), None)
        note("deleted", cmd[8:])
        return ["OK"]
    if cmd.startswith("AT+CMGS="):
        global cmgs
        cmgs = int(cmd[8:])
        os.write(master, b"\r\n> ")
        return []
    return ["OK"]   # ATE0, AT+CMEE, AT+CLIP, AT+CMGL, AT+CSDVC, AT+CMUT, AT+CLVL, AT+VTS, ...


buf = b""
while True:
    ready, _, _ = select.select([master], [], [], 0.1)
    if ready:
        buf += os.read(master, 4096)
        if cmgs is not None and b"\x1a" in buf:
            pdu, buf = buf.split(b"\x1a", 1)
            cmgs = None
            if os.path.exists(os.path.join(d, "sms_fail")):
                send("+CMS ERROR: 500")
            else:
                note("sent", pdu.decode().strip())
                send("+CMGS: 1", "OK")
        while cmgs is None and b"\r" in buf:
            line, buf = buf.split(b"\r", 1)
            cmd = line.decode(errors="replace").strip()
            if cmd:
                send(*answer(cmd))
    if trigger("ring") and not call:
        call = [1, 4, "+61400000000"]
        send("RING", '+CLIP: "+61400000000",145,,,,0')
    if trigger("hangup") and call:
        call = None
        send("NO CARRIER")
    if trigger("restart"):
        if gps():
            gps(False)
        send("RDY")
    path = os.path.join(d, "sms")
    bank = os.path.join(d, "sms_bank")
    if os.path.exists(bank):
        i = max(memory, default=0) + 1
        with open(bank) as f:
            memory[i] = deliver_pdu(f.read().strip(), "0DD0" + pack7("My Bank"))
        os.unlink(bank)
        send('+CMTI: "ME",%d' % i)
    bad = trigger("sms_bad")
    if bad or os.path.exists(path):
        i = max(memory, default=0) + 1
        if bad:
            memory[i] = "0001000000"   # a SUBMIT, not a DELIVER
        else:
            with open(path) as f:
                memory[i] = deliver_pdu(f.read().strip())
            os.unlink(path)
        send('+CMTI: "ME",%d' % i)
