#!/usr/bin/env python3
"""Fake gateway: builds a fake file system and answers miIO requests. pip install cryptography
Usage: fake_gateway.py [folder] [udp-port]"""
import hashlib, json, os, socket, sqlite3, sys, threading
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

R = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.tmp/test/fakegw")
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 15433
TOKEN = b"0123456789abcdef"

def w(p, s):
    p = R + p
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "wb").write(s if isinstance(s, bytes) else s.encode())

w("/data/miio/device.token", TOKEN)
w("/data/miio/device.conf", "did=111\nkey=x\nmac=AA:BB:CC:DD:EE:FF\nmodel=lumi.gateway.mgl03\n")
w("/data/gwinfo.pass", "tést pässword: 1%\n")
w("/kmsg", "boot: something else\n<4>wlan0: Deauthenticated by AP - AA:BB:CC:DD:EE:FF\n")
w("/var/log/miio_client.log", "[I] x: OFFLINE reason 15 dns nok\n[D] offline ping ok VISIBLE\n[D] wifi psk \"SECRET1\" SECRET2\n[D] offline bind_key=SECRET\n"
  "[D] wifi 00 11 22 33 44 55 66 77 88 99\n[D] online 00112233445566778899aabbccddeeff\n[D] nothing SECRET\n")
w("/data/miio/device.country", "de\n")
w("/data/zigbee/device.info", json.dumps({"devInfo": [{"did": "lumi.a1", "model": "lumi.sensor_switch"}, {"did": "lumi.a2", "model": "lumi.sensor_switch"}]}, separators=(",", ":")))
w("/etc/rootfs_fw_info", "version=1.5.6_0001\nmod=20231031\n")
w("/proc/uptime", "7527163.2 1\n"); w("/proc/loadavg", "0.31 0.2 0.1 1/80 9\n"); w("/proc/version", "Linux version 3.10.90 (test)\n")
w("/proc/meminfo", "MemTotal: 58384 kB\nMemFree: 8720 kB\nBuffers: 2416 kB\nCached: 14000 kB\n")
w("/proc/net/arp", "IP address HW type Flags HW address Mask Device\n192.168.1.50 0x1 0x2 aa:bb:cc:00:11:22 * wlan0\n")
w("/proc/10/comm", "basic_app\n"); w("/proc/10/statm", "100 90 5\n")
w("/dev/buzzer", ""); w("/bin/ash", ""); w("/sys/class/net/wlan0/x", "")
for g in (54, 56, 57):
    w(f"/sys/class/gpio/gpio{g}/direction", "out\n"); w(f"/sys/class/gpio/gpio{g}/value", "0\n")
db = R + "/data/miio/mible_local.db"
if os.path.exists(db): os.unlink(db)
c = sqlite3.connect(db)
c.execute("CREATE TABLE gateway_authed_table(macpid CHAR(16) PRIMARY KEY NOT NULL, mac CHAR(12) NOT NULL, pid INTEGER NOT NULL, token CHAR(24) NOT NULL, did CHAR(20) NOT NULL, beaconkey CHAR(40) NOT NULL)")
for i in range(3): c.execute("insert into gateway_authed_table values(?,?,?,?,?,?)", (f"{i:016d}", f"{i:06x}38c1a4", 9538 if i else 1371, "SECRETTOKEN", f"blt.3.{i}", "SECRETKEY"))
c.commit(); c.close()

key = hashlib.md5(TOKEN).digest(); iv = hashlib.md5(key + TOKEN).digest()
def crypt(d, enc):
    x = Cipher(algorithms.AES(key), modes.CBC(iv)); x = x.encryptor() if enc else x.decryptor()
    return x.update(d) + x.finalize()

def agent():  # the gateway's internal channel (beeper)
    p = R + "/tmp/miio_agent.socket"; os.makedirs(R + "/tmp", exist_ok=True)
    if os.path.exists(p): os.unlink(p)
    s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); s.bind(p); s.listen()
    while True: print("miio_agent:", s.accept()[0].recv(999), flush=True)
threading.Thread(target=agent, daemon=True).start()

V = {(6, 6): 1, (3, 1): 0, (3, 9): 15, (3, 10): 2147483647, (3, 11): 2, (7, 1): 1}
u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.bind(("127.0.0.1", PORT)); print("ready:", R, PORT, flush=True)
head = bytes.fromhex("2131002000000000") + (111).to_bytes(4, "big") + (500).to_bytes(4, "big") + bytes(16)
while True:
    d, a = u.recvfrom(4096)
    if len(d) == 32: u.sendto(head, a); continue
    assert d[16:32] == hashlib.md5(d[:16] + TOKEN + d[32:]).digest(), "bad checksum"
    q = crypt(d[32:], False); q = json.loads(q[: -q[-1]].rstrip(b"\0")); m = q["method"]; o = {"id": q["id"]}
    if m.endswith("_properties"):
        for p in q["params"]:
            k = (p["siid"], p["piid"])
            if k not in V: p["code"] = -4001; continue
            if m[0] == "s": V[k] = p.pop("value")
            else: p["value"] = V[k]
            p["code"] = 0
        o["result"] = q["params"]
    elif m == "miIO.info": o["result"] = {"model": "lumi.gateway.mgl03", "token": "SECRET", "keys": ["x]\"SECRET", "SECRET,SECRET"], "netkey": {"a": ["SECRET"], "b": {"c": "SECRET"}},
        "n": json.dumps({"beaconkey": "SECRET", "keys": ["x]\"SECRET", "SECRET\\"], "end": "VISIBLE"}), "end": "VISIBLE",
        "x1": "00112233445566778899aabbccddeeff", "x2": "Zm9vYmFy\/HIDDEN+1234567890==", "mac": "AA:BB:CC:DD:EE:FF", "addr": "0x00158D0001234567"}
    else: o["error"] = {"code": -9999, "message": "user ack timeout"}
    b = json.dumps(o).encode(); n = 16 - len(b) % 16
    u.sendto(head + crypt(b + bytes([n]) * n, True), a)
