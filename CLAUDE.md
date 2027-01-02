# worgen-migatewaytools

Tools for a modded Xiaomi mgl03 gateway. Each module has its own folder with its own `CLAUDE.md`. This file holds the shared knowledge and applies to every module.

- `gwinfo/`: web page (control, status, discovery)
- `docs/FINDINGS.md`: detailed findings. **Read it before claiming anything about the device**, and record new results there.
- `CHANGELOG.md`: versions of every module, newest first
- `README.md`: for users: what it is, preparing the gateway, getting the tokens; pictures in `docs/images/`
- `docs/INSTALL.md`: installing, starting at boot, updating, removing
- `docs/IDEAS.md`: ideas for later; none of them is a task until the user asks for it
- `THIRD_PARTY.md`: code and data from others with their licences; update it when something is added
- `tests/fake_gateway.py`: fake gateway, shared by all modules

## Language
- **The project language is English**: code, comments, UI texts, error messages, test output, docs, file names, commit messages.
- **Talk to the user in Hungarian**, in a direct style.

## Way of working
- **Build only what the user asks for.** If they ask a question, answer it, do not start developing.
- This server **cannot reach the gateway**. The user downloads the finished program and tries it. Do not say something works on the device until they have confirmed it.
- **Look in the firmware first, and only then online.** Experience shows the answer is usually there.
- Give only a few copy-paste commands at a time, and check first that they exist in the gateway's shell (see the pitfalls).
- Create a folder for shared code (`common/`) only once two modules use it.
- All temporary files go into the project's `.tmp/` folder (not in the repo).

## The device in short
`lumi.gateway.mgl03`, firmware 1.5.6_0001, zvldz mod 20231031. RTL8197F, MIPS 24Kc (mips32r2, little-endian, **no FPU**), Linux 3.10.90, uClibc 0.9.33, 64 MB RAM, `/data` is writable (about 42 MB free), the root is read-only.

**Build target:** `mipsel-linux-musleabi`, `-mcpu=mips32r2+soft_float`, static. For Go: `GOARCH=mipsle GOMIPS=softfloat`. The same task took about 170 kB in C and about 7.5 MB in Go, so **C is the default**.

## Pitfalls
**Shell (BusyBox 1.22.1)**
- `grep` has no `-E`, only basic regular expressions. `df` has no `-h`; plain `df` prints kB.
- There is no `mosquitto_sub` or `mosquitto_pub`, only the server (`mosquitto`).
- Available: `curl`, `nano`, `htop`, `socat`, `tcpdump`, `strace`, `openssl`. Rely on `wget` for plain HTTP only; for HTTPS use `curl -k`, then `md5sum`.
- On binary files (`*.db`) `grep` may dump the raw content, keys included. Do not ask for that.
- `set_led.sh` is a ready-made command, but `get_arming_state`, `start_alarm`, `get_all_rules` and the like are **internal message names, not shell commands**.

**Data**
- `mible_local.db` stores a numeric code (pid), not a type name; the fields follow each other without spaces. Read it as SQLite.
- Bluetooth events do not appear on MQTT without `openmiio_agent`; Zigbee events (`zigbee/send`) do.
- The gateway is not expected to understand BTHome advertisements, only Xiaomi's own format.
- Two MQTT clients with the same ID keep kicking each other off. Each module needs a different ID.
- The telnet login prints the token and the key. Ask the user to leave that part out.

**System**
- 3.10 kernel: `/proc/meminfo` has no `MemAvailable`.
- There is no `/opt`, so Entware cannot simply be installed.
- Wi-Fi devices do not go through the gateway. They can only be found on the network.
- The stock program also sets the LED, so a colour you set may disappear.

## ⛔ Never run these, and never ask the user to
`flash`, `fw_update`, `run_ble_dfu.sh`, `boot_ble_dfu.sh`, `factory_test`, `factory_reset.sh`, `network_reset.sh`, `miio_restore.sh`, `recover_hk.sh`, `reinit.sh`, `scan_ble.sh`, any `reset_*` or `wifi_*`, `zigbee_reset.sh`, `ubiformat`, `ubimkvol`, `nandwrite`, `boot_ctrl` for writing. They can take the device off the network or make it unusable. The user should not update the firmware from Mi Home either.

## Secrets
Token, `key`, `did`, `device.conf`, beaconkey, `mible_local.db`, `gwinfo.pass`, `gwinfo.devices`, the `keys/` folder, the user's IP and MAC addresses, the downloaded Discovery report: **none of these may go into the repo**, a log or a commit message. No GitHub token may go onto the gateway. Do not suggest port forwarding: telnet and MQTT run there without a password.

## Getting files onto the gateway
The user guide is `docs/INSTALL.md`; keep it up to date. Programs go to `/data/bin/`, settings and passwords of every module to `/data/worgen-migatewaytools/`, never into the stock programs' folders. Only `/data/run.sh` stays outside, because the firmware starts it.

Give the md5 with every release. The gateway cannot download from a private repo; in that case the file goes through the user's computer (`python -m http.server 8000`, then `wget http://PC_IP:8000/FILE`). From a public release:
```sh
mkdir -p /data/bin && curl -k -L -o /data/bin/MODULE.new URL && md5sum /data/bin/MODULE.new
# if the md5 matches:
chmod +x /data/bin/MODULE.new && mv /data/bin/MODULE.new /data/bin/MODULE
/data/bin/MODULE --restart   # gwinfo 0.4.0 or later; it runs as a service, no nohup needed
```
Set up automatic start (`/data/run.sh`) only after it has run stably for a few days and the user has asked for it.
