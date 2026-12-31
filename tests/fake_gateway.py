#!/usr/bin/env python3
"""Fake gateway: builds a fake file system and plays the internal message hub (miio_agent). Also plays Wi-Fi lamps, a plug and miio_client.
Usage: fake_gateway.py [folder [miIO port [cloud client port]]]. Needs the cryptography package."""
import hashlib, json, os, socket, sqlite3, sys, threading
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

R = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.tmp/test/fakegw")
MI = int(sys.argv[2]) if len(sys.argv) > 2 else 15432
CLOUD = int(sys.argv[3]) if len(sys.argv) > 3 else 15433

def w(p, s):
    p = R + p
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "wb").write(s if isinstance(s, bytes) else s.encode())

w("/data/miio/device.conf", "did=111\nkey=x\nmac=AA:BB:CC:DD:EE:FF\nmodel=lumi.gateway.mgl03\n")
w("/data/worgen-migatewaytools/gwinfo.pass", "tést pässword: 1%\n")
w("/kmsg", "boot: something else\n<4>wlan0: Deauthenticated by AP - AA:BB:CC:DD:EE:FF\n")
w("/var/log/miio_client.log", "[I] x: OFFLINE reason 15 dns nok\n[D] offline ping ok VISIBLE\n[D] wifi psk \"SECRET1\" SECRET2\n[D] offline bind_key=SECRET\n"
  "[D] wifi 00 11 22 33 44 55 66 77 88 99\n[D] online 00112233445566778899aabbccddeeff\n[D] nothing SECRET\n")
w("/data/miio/device.country", "de\n")
w("/data/zigbee/device.info", json.dumps({"devInfo": [{"did": "lumi.a1", "model": "lumi.sensor_switch"}, {"did": "lumi.a2", "model": "lumi.sensor_switch"}]}, separators=(",", ":")))
w("/etc/rootfs_fw_info", "version=1.5.6_0001\nmod=20231031\n")
w("/proc/uptime", "7527163.2 1\n"); w("/proc/loadavg", "0.31 0.2 0.1 1/80 9\n"); w("/proc/version", "Linux version 3.10.90 (test)\n")
w("/proc/meminfo", "MemTotal: 58384 kB\nMemFree: 8720 kB\nBuffers: 2416 kB\nCached: 14000 kB\n")
w("/proc/net/arp", "IP address HW type Flags HW address Mask Device\n192.168.1.50 0x1 0x2 aa:bb:cc:00:11:22 * wlan0\n")
w("/proc/11/comm", "basic_gw\n"); w("/proc/11/statm", "100 90 5\n"); w("/proc/10/comm", "basic_app\n"); w("/proc/10/statm", "100 90 5\n")
w("/dev/buzzer", ""); w("/bin/ash", ""); w("/sys/class/net/wlan0/x", "")
for g in (54, 56, 57):
    w(f"/sys/class/gpio/gpio{g}/direction", "out\n"); w(f"/sys/class/gpio/gpio{g}/value", "0\n")
def ln(p, to):
    p = R + p; os.makedirs(os.path.dirname(p), exist_ok=True)
    if not os.path.islink(p): os.symlink(to, p)
w("/sys/bus/i2c/devices/i2c-1/name", "Synopsys DesignWare I2C adapter\n"); ln("/sys/bus/platform/devices/serial8250/driver", "../../../bus/platform/drivers/serial8250")
w("/sys/bus/platform/devices/serial8250/modalias", "platform:serial8250\n")
ln("/sys/class/tty/ttyS1/device", "../../../serial8250"); w("/sys/class/tty/ptyp0/dev", "2:0\n")
for k, v in (("label", "rtl-gpio"), ("base", "0"), ("ngpio", "32")): w("/sys/class/gpio/gpiochip0/" + k, v + "\n")
ln("/proc/10/fd/3", "/dev/ttyS1"); ln("/proc/10/fd/4", "/dev/ttyS1"); ln("/proc/10/fd/0", "/dev/null"); ln("/proc/10/fd/5", "socket:[1]")
w("/proc/tty/driver/serial", "serinfo:1.0 driver revision:\n1: uart:16550A mmio:0x18147000 irq:46 tx:5 rx:7340032 fe:7 RTS\n2: uart:16550A mmio:0x18147800 irq:47 tx:5 rx:2048 oe:1351 RTS\n")
db = R + "/data/miio/mible_local.db"
if os.path.exists(db): os.unlink(db)
c = sqlite3.connect(db)
c.execute("CREATE TABLE gateway_authed_table(macpid CHAR(16) PRIMARY KEY NOT NULL, mac CHAR(12) NOT NULL, pid INTEGER NOT NULL, token CHAR(24) NOT NULL, did CHAR(20) NOT NULL, beaconkey CHAR(40) NOT NULL)")
for i in range(3): c.execute("insert into gateway_authed_table values(?,?,?,?,?,?)", (f"{i:016d}", f"{i:06x}38c1a4", 9538 if i else 1371, "SECRETTOKEN", f"blt.3.{i}", "SECRETKEY"))
c.commit(); c.close()

V = {(6, 6): 1, (3, 1): 0, (3, 9): 15, (3, 10): 2147483647, (3, 11): 2, (7, 1): 1}
SECRETS = {"model": "x", "token": "SECRET", "keys": ["x]\"SECRET", "SECRET,SECRET"], "netkey": {"a": ["SECRET"], "b": {"c": "SECRET"}},
    "n": json.dumps({"beaconkey": "SECRET", "keys": ["x]\"SECRET", "SECRET\\"], "end": "VISIBLE"}), "end": "VISIBLE",
    "x1": "00112233445566778899aabbccddeeff", "x2": "Zm9vYmFy\\/HIDDEN+1234567890==", "mac": "AA:BB:CC:DD:EE:FF", "addr": "0x00158D0001234567"}
# which program registered what, as seen in the firmware; like the real hub, a message to the wrong address gets no reply
OWN = {16: "miIO.get_time_info miIO.get_mijia_local_auto_ver miIO.get_all_lan_devices miIO.get_all_rules", 32: "get_properties set_properties"}

# Wi-Fi devices: address, id, token, model, state. 201 knows numbered properties, 202 only the old commands, 203 has moved to another address,
# 204 has no power, 205 has a new token
LAMPS = {201: ("127.0.0.2", "yeelink.light.color5", {(2, 1): True, (2, 2): 80, (2, 3): 4000, (2, 4): 16711680, (2, 5): 2}),
    202: ("127.0.0.3", "yeelink.light.ceiling22", {"power": "on", "bright": "60", "ct": "3500", "active_mode": "0", "nl_br": "7"}),
    203: ("127.0.0.4", "cuco.plug.v2eur", {(2, 1): True, (2, 3): 0, (11, 2): 743}), 205: ("127.0.0.6", "yeelink.light.color5", {(2, 1): True})}
tok = lambda i: hashlib.md5(b"SECRET%d" % i).digest()
def block(name, i, ip, model, token): return f"   ---------\n   NAME:     {name}\n   ID:       {i}\n   MAC:      AA:BB:CC:00:00:01\n   IP:       {ip}\n   TOKEN:    {token}\n   MODEL:    {model}\n"
w("/data/worgen-migatewaytools/gwinfo.devices", 'Devices found for server "de" @ home "1":\n' + block("LED ágy", 201, "127.0.0.2", LAMPS[201][1], tok(201).hex()) + block("Ceiling", 202, "127.0.0.3", LAMPS[202][1], tok(202).hex())
  + block("Plug KLÍMA", 203, "127.0.0.9", LAMPS[203][1], tok(203).hex()) + block("LED no power", 204, "127.0.0.5", LAMPS[201][1], tok(204).hex())
  + block("LED new token", 205, "127.0.0.6", LAMPS[201][1], tok(1).hex()) + block("Clock <b>room</b>", "blt.3.1", "5.6.7.8", "miaomiaoce.sensor_ht.o2", "00112233445566778899aabb")
  + "   ---------\n   NAME:     Room button\n   ID:       lumi.a1\n   MODEL:    lumi.sensor_switch.v2\n" + block("Camera", 206, "127.0.0.7", "some.camera.x", tok(206).hex()))

def lamp(i):
    ip, model, st = LAMPS[i]; T = tok(i); key = hashlib.md5(T).digest(); iv = hashlib.md5(key + T).digest()
    def crypt(d, enc): x = Cipher(algorithms.AES(key), modes.CBC(iv)); x = x.encryptor() if enc else x.decryptor(); return x.update(d) + x.finalize()
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind((ip, MI)); stamp = 500
    head = lambda n: bytes.fromhex("2131") + n.to_bytes(2, "big") + bytes(4) + i.to_bytes(4, "big") + stamp.to_bytes(4, "big")
    LAMPS[i] += (lambda a: s.sendto(head(32) + b"\xff" * 16, a),)
    while True:
        d, a = s.recvfrom(4096)
        if len(d) == 32: LAMPS[i][3](a); continue
        if d[16:32] != hashlib.md5(d[:16] + T + d[32:]).digest() or int.from_bytes(d[12:16], "big") <= stamp: continue  # wrong token or a repeated stamp: silence, like the real ones
        stamp = int.from_bytes(d[12:16], "big"); q = crypt(d[32:], False); q = json.loads(q[: -q[-1]].rstrip(b"\0")); m, p = q["method"], q["params"]
        print("lamp", i, m, p, flush=True); r = None
        if "power" in st:
            if m == "get_prop": r = [st.get(k, "") for k in p]
            if m == "set_power": st["power"] = p[0]; r = ["ok"]; st["active_mode"] = "1" if p[3:] == [5] else "0"
            if m in ("set_bright", "set_ct_abx"): st["bright" if m == "set_bright" else "ct"] = str(p[0]); r = ["ok"]
        elif m == "get_properties": r = [{**x, "code": 0, "value": st[x["siid"], x["piid"]]} if (x["siid"], x["piid"]) in st else {**x, "code": -4001} for x in p]
        elif m == "set_properties":
            r = []
            for x in p:
                st[x["siid"], x["piid"]] = x.pop("value"); r.append({**x, "code": 0})
                if x["piid"] in (3, 4) and (2, 5) in st: st[2, 5] = 5 - x["piid"]  # white light: mode 2, colour: mode 1
        o = {"id": q["id"], "result": r} if r else {"id": q["id"], "error": {"code": -32601, "message": "method not found"}}
        o = json.dumps(o, separators=(",", ":")).encode(); k = 16 - len(o) % 16; o = crypt(o + bytes([k]) * k, True); h = head(len(o) + 32)
        s.sendto(b"\x21\x31\0\x30" + bytes(12) + b"forged checksum!" + bytes(16), a)  # must be ignored
        s.sendto(h + hashlib.md5(h + T + o).digest() + o, a)
for i in list(LAMPS): threading.Thread(target=lamp, args=(i,), daemon=True).start()
def everyone():  # the greeting sent to the whole network
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1); s.bind(("127.255.255.255", MI))
    while True:
        a = s.recvfrom(64)[1]
        for x in LAMPS.values(): x[3](a)
threading.Thread(target=everyone, daemon=True).start()
def cloud():  # miio_client: miio_agent hands it the messages meant for the cloud
    s = socket.create_server(("127.0.0.1", CLOUD))
    while True: c = s.accept()[0]; threading.Thread(target=lambda c=c: [0 for _ in iter(lambda: c.recv(9999), b"")], daemon=True).start()
threading.Thread(target=cloud, daemon=True).start()

def client(c):
    bound = False; say = lambda o: c.send(json.dumps(o, separators=(",", ":")).encode())
    while d := c.recv(9999):
        q = json.loads(d); m = q["method"]; to = q.get("_to")
        if m == "bind": bound = True; continue
        if to == 1: print("beeper:", q["params"], flush=True)
        if not bound or m not in OWN.get(to, "").split(): continue
        if m.endswith("_properties"):
            for p in q["params"]:
                k = (p["siid"], p["piid"])
                if k not in V: p["code"] = 0; p["value"] = 0; continue  # like the real basic_app
                if m[0] == "s": V[k] = p.pop("value")
                else: p["value"] = V[k]
                p["code"] = 0
            say({"id": q["id"], "result": q["params"], "_from": to})
        else:
            say({"id": q["id"], "method": "local.status", "params": "not a reply"}); say({"id": 1, "result": "someone else's"})
            say({"result": SECRETS if m == "miIO.get_time_info" else [{"id": 5}], "id": q["id"], "_from": to})
    c.close()

p = R + "/tmp/miio_agent.socket"; os.makedirs(R + "/tmp", exist_ok=True)
if os.path.exists(p): os.unlink(p)
s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); s.bind(p); s.listen(); print("ready:", R, flush=True)
while True: threading.Thread(target=client, args=(s.accept()[0],), daemon=True).start()
