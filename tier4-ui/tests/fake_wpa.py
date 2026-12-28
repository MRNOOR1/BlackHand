"""A wpa_supplicant stand-in for ui.sh: its control socket, <dir>/wpa, with one
network from the config file (Home, in use) and four in range. Usage:
fake_wpa.py <dir>. The networks it knows are written to <dir>/wpa-known."""
import hashlib, os, socket, sys, time

d = sys.argv[1]
path = os.path.join(d, "wpa")
if os.path.exists(path):
    os.unlink(path)
s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
s.bind(path)

CAFE = "Caf\u00e9 2".encode()
KEY = hashlib.pbkdf2_hmac("sha1", b"pass.Word1", CAFE, 4096, 32).hex()
nets = {0: {"ssid": b"Home".hex(), "psk": "x"}}
current, off, joining, refused = 0, False, None, set()


def escaped(h):
    return "".join(chr(b) if 32 <= b < 127 and b != 92 else "\\x%02x" % b for b in bytes.fromhex(h))


def usable(n):
    return n["ssid"] == b"Home".hex() or n.get("key_mgmt") == "NONE" or \
        (n["ssid"] == CAFE.hex() and n.get("psk") == KEY and n.get("proto") == "RSN")


def answer(cmd):
    global current, off, joining
    verb, _, rest = cmd.partition(" ")
    if joining and time.time() > joining[1]:
        if usable(nets[joining[0]]):
            current = joining[0]
        else:
            refused.add(joining[0])
        joining = None
    if verb == "STATUS":
        if off or current is None:
            return "wpa_state=%s\naddress=aa\n" % ("DISCONNECTED" if off else "SCANNING")
        return "bssid=aa\nfreq=2437\nssid=%s\nid=%d\nmode=station\nwpa_state=COMPLETED\nip_address=10.0.0.%d\n" % (
            escaped(nets[current]["ssid"]), current, 5 + current)
    if verb == "LIST_NETWORKS":
        return "network id / ssid / bssid / flags\n" + "".join(
            "%d\t%s\tany\t%s\n" % (i, escaped(n["ssid"]), "[CURRENT]" if i == current else
                                   "[TEMP-DISABLED]" if i in refused else "") for i, n in nets.items())
    if verb == "SCAN_RESULTS":
        return "bssid / frequency / signal level / flags / ssid\n" \
            "a1\t2437\t-70\t[WPA2-PSK-CCMP][ESS]\tHome\n" \
            "a2\t2437\t-50\t[WPA2-PSK-CCMP][WPS][ESS]\t" + escaped(CAFE.hex()) + "\n" \
            "a3\t2437\t-60\t[ESS]\tFree\n" \
            "a4\t2437\t-80\t[WPA2-SAE-CCMP][ESS]\tModern\n" \
            "a5\t2437\t-40\t[WPA2-PSK-CCMP][ESS]\t\n"
    if verb == "ADD_NETWORK":
        i = max(nets) + 1
        nets[i] = {"ssid": ""}
        return "%d\n" % i
    if verb == "SET_NETWORK":
        i, key, value = rest.split(" ", 2)
        nets[int(i)][key] = value
    elif verb == "GET_NETWORK":
        i, key = rest.split(" ")
        return nets[int(i)].get(key, "FAIL\n")
    elif verb == "REMOVE_NETWORK":
        del nets[int(rest)]
        refused.discard(int(rest))
        joining = joining if joining and joining[0] in nets else None
        if current == int(rest):
            current = 0
    elif verb == "SELECT_NETWORK":
        current, off, joining = None, False, (int(rest), time.time() + 1)
    elif verb == "ENABLE_NETWORK":
        if current is None and rest == "all":
            current = 0
    elif verb == "DISCONNECT":
        off = True
    elif verb == "RECONNECT":
        off = False
    with open(os.path.join(d, "wpa-known"), "w") as f:
        f.write("".join("%s %s\n" % (escaped(n["ssid"]), n.get("psk", "-")) for n in nets.values()))
    return "OK\n"


while True:
    cmd, client = s.recvfrom(4096)
    s.sendto(answer(cmd.decode()).encode(), client)
