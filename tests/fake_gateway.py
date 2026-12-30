#!/usr/bin/env python3
"""Fake gateway: builds a fake file system and plays the internal message hub (miio_agent). Usage: fake_gateway.py [folder]"""
import json, os, socket, sqlite3, sys, threading

R = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.tmp/test/fakegw")

def w(p, s):
    p = R + p
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "wb").write(s if isinstance(s, bytes) else s.encode())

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
def ln(p, to):
    p = R + p; os.makedirs(os.path.dirname(p), exist_ok=True)
    if not os.path.islink(p): os.symlink(to, p)
w("/sys/bus/i2c/devices/i2c-1/name", "Synopsys DesignWare I2C adapter\n"); ln("/sys/bus/platform/devices/serial8250/driver", "../../../bus/platform/drivers/serial8250")
w("/sys/bus/platform/devices/serial8250/modalias", "platform:serial8250\n")
ln("/sys/class/tty/ttyS1/device", "../../../serial8250"); w("/sys/class/tty/ptyp0/dev", "2:0\n")
for k, v in (("label", "rtl-gpio"), ("base", "0"), ("ngpio", "32")): w("/sys/class/gpio/gpiochip0/" + k, v + "\n")
ln("/proc/10/fd/3", "/dev/ttyS1"); ln("/proc/10/fd/4", "/dev/ttyS1"); ln("/proc/10/fd/0", "/dev/null"); ln("/proc/10/fd/5", "socket:[1]")
w("/proc/tty/driver/serial", "serinfo:1.0 driver revision:\n1: uart:16550A mmio:0x18147000 irq:46 tx:5 rx:7\n")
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
OWN = {4: "get_coordinator_info get_zigbee_channel get_zigbee_version get_transmit_power get_device_list get_timezone miIO.get_ota_state miIO.get_ota_progress",
    2: "miIO.ble_gateway_state miIO.ble_gateway_version miIO.ble_mesh_relay_get miIO.ble_mesh_ttl_get miIO.ble_mesh_frnd_get get_common_lib_version",
    16: "miIO.get_time_info miIO.get_all_rules miIO.get_mijia_local_auto_ver miIO.query_scene_timestamp miIO.get_all_lan_devices", 8: "test.get_hk_ver", 32: "get_properties set_properties"}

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
                if k not in V: p["code"] = -4001; continue
                if m[0] == "s": V[k] = p.pop("value")
                else: p["value"] = V[k]
                p["code"] = 0
            say({"id": q["id"], "result": q["params"], "_from": to})
        elif m == "get_transmit_power": say({"error": {"code": -5033, "message": "timeout"}, "id": q["id"], "_from": to})
        else:
            say({"id": q["id"], "method": "local.status", "params": "not a reply"}); say({"id": 1, "result": "someone else's"})
            say({"result": SECRETS if m == "get_coordinator_info" else [{"id": 5}], "id": q["id"], "_from": to})
    c.close()

p = R + "/tmp/miio_agent.socket"; os.makedirs(R + "/tmp", exist_ok=True)
if os.path.exists(p): os.unlink(p)
s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); s.bind(p); s.listen(); print("ready:", R, flush=True)
while True: threading.Thread(target=client, args=(s.accept()[0],), daemon=True).start()
