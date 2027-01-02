# Findings: lumi.gateway.mgl03

Legend: ✅ seen on the user's device · 📦 from the unpacked 1.5.6_0001 mod firmware · 🌐 from an external source · ❓ not tried yet

## Hardware
| Part | Details | Source |
|---|---|---|
| Processor and Wi-Fi | Realtek RTL8197F(S), MIPS 24Kc V8.5, 660 BogoMIPS, mips32r2, 2.4 GHz | ✅ 🌐 |
| RAM | 58384 kB visible (64 MB), about 8.7 MB completely free | ✅ |
| Flash | 128 MB NAND | ✅ 🌐 |
| Zigbee | Silicon Labs EFR32MG1B232, `/dev/ttyS2`, 115200 | ✅ 🌐 |
| Bluetooth | Silicon Labs EFR32BG, Xiaomi MHCB03P module, `/dev/ttyS1` | ✅ 🌐 |
| Other | beeper (`/dev/buzzer`), RGB LED, button (`/dev/input/event0`), microUSB | 📦 🌐 |
| Headers | UART (3.3 V) and Ethernet (4 pads, needs a transformer). `rcS` turns `eth0` off. | 📦 🌐 |

Photo of the board: serrj-sv/lumi.gateway.mgl03, `media/mgl03_back_uart_eth.jpg`

## LED ✅
`set_led.sh R G B` writes to the `/sys/class/gpio/gpioN/value` files, 1 = on.

| Pin | Colour | Position in `set_led.sh` |
|---|---|---|
| 57 | red | 1st |
| 56 | green | 2nd |
| 54 | blue | 3rd |

`0 0 1` is blue, `0 1 1` cyan, `1 1 1` white. There is no brightness control.
Other pins in the scripts 📦: 31 resets the Bluetooth chip, 18 resets the Zigbee chip. **Do not touch them.**

## Partitions ✅
| mtd | Name | Size |
|---|---|---|
| 0–3 | bootloader, boot_info, factory, mtd_oops | 640 kB, then 128 kB each |
| 4 | bbt | 1 MB |
| 5, 6 | linux_1, rootfs_1 | 3 MB, 25 MB |
| 7, 8 | linux_2, rootfs_2 | 3 MB, 25 MB |
| 9 | homekit | 1 MB |
| 10 | AppData, UBIFS on `/data` | 56 MB, about 42 MB free |

## Running programs ✅
| Program | Task |
|---|---|
| `miio_client` | cloud and Mi Home, local TCP 54322 and 54323 |
| `miio_agent` | internal message hub, `/tmp/miio_agent.socket` |
| `basic_gw` | hardware: LED, beeper, button |
| `basic_app` | alarm mode, gateway properties |
| `Lumi_Z3GatewayHost_MQTT`, `zigbee_agent`, `zigbee_gw` | Zigbee |
| `silabs_ncp_bt` | Bluetooth and Mesh, uses the most memory |
| `mijia_automation` | Mi Home rules that run locally |
| `homekitserver` | Apple HomeKit |
| `central_lite` | connection to a Xiaomi central hub |
| `mosquitto` | MQTT, 1883, on every interface, no password |

`app_monitor.sh` watches these and restarts any that stop 📦. Open TCP ports: 23, 1883, and locally 54322 and 54323.

## Startup 📦
`/etc/init.d/rcS`: mounts `/data`, starts `telnetd` and `mosquitto`, then runs `/data/scripts/startup.sh` if it exists, otherwise the stock `startup.sh`. `/data/run.sh` runs at the end if it is executable. **`/data/scripts/startup.sh` replaces the stock startup, so do not use it.**

`run.sh` is started in the background after the stock startup has finished. At that point `mosquitto` and `miio_agent` have been started, but Wi-Fi may not be connected yet.

## Where files go 📦
- **Stock programs:** the binaries are in the read-only `/bin`, and most keep their data in their own `/data/<program>/` folder (`/data/basic_app`, `/data/zigbee_gw`, `/data/mijia_automation`, `/data/central_lite`). Some files sit directly in `/data` (`passwd`, `shadow`, `ble_info`, the mod's `dropbear_*_host_key`).
- **The mod's additions:** `/etc/profile` adds `/data/bin` to `PATH` and `/data/lib` to `LD_LIBRARY_PATH`, but only for login sessions, not for `run.sh`. `/.profile` points to `/data/.profile`.
- **Our choice:** programs in `/data/bin/`, settings, passwords and logs in `/data/worgen-migatewaytools/`, startup from `/data/run.sh`. See [INSTALL.md](INSTALL.md).
- `/data` is UBIFS on its own partition (mtd10), mounted with `sync`. If mounting fails, `rcS` may reformat it. `/tmp` and `/var` are in RAM.
- `/data/miio` may be an encrypted (ecryptfs) mount, so do not put anything there.
- `factory_reset.sh` deletes everything in `/data` except names containing `ble_info`, `mount_ok`, `passwd`, `shadow` or `hw_setting`, then restores a few stock files. `network_reset.sh` only deletes stock files.

## Internal messages
Addresses in `miio_agent` 🌐 (openmiio_agent): 1 `basic_gw`, 2 Bluetooth, 4 Zigbee, 8 HomeKit, 16 automation, 32 `basic_app`, 128 central.

- **Beeper** ✅: `{"id":1,"_to":1,"method":"local.status","params":"start_alarm,SECONDS,1-3"}`, to stop: `stop_alarm`. Sound patterns in the firmware 📦: `alarm_long_one`, `alarm_short_one`, `alarm_short_two`.
- **Properties through the hub** 📦 ✅ works on the device: connect to the socket (`SOCK_SEQPACKET`), send `{"method":"bind","address":64}`, then `{"id":1,"_to":32,"method":"get_properties","params":[{"did":"…","siid":3,"piid":1}]}`. The reply is `{"id":1,"result":[{"code":0,…,"value":0}],"_from":32}`. Without `bind` no reply arrives. Reading works, writing 6.6 (night light) works; writing 3.1 (alarm mode) ❓.
  - `basic_app` answers `code: 0`, `value: 0` for **any** number, existing or not (360 of 360), so a successful reply does not prove that a property exists. Only non-zero values mean something: 3.10, 3.13, 3.16, 3.19 (2147483647, no limit), 3.11, 3.14, 3.17, 3.20 (3, loud), 6.6 (1).
- **Button press on MQTT** ✅: one press gives two raw `gw/<EUI>/MessageReceived` messages (cluster 0x0006, probably press and release) and one `zigbee/send` report with `13.1.85` = 1. The report also carries `rssi` (-43, -44 dBm seen), so the signal strength is known at every press, without waiting for a heartbeat. `zseq` equals the sequence number in the second raw message and grew by 2 per press, so a gap may reveal a lost press ❓. `gwinfo` counts the holes per device from the raw messages.
- **Discovery from raw Zigbee messages** 📦 ❓: every message on `gw/<EUI>/MessageReceived` names the sender (`eui64`, short address), the endpoint and the cluster. So any device that talks can be found without its cooperation, unknown models included, and the clusters show what it can do: 0x0006 on/off, 0x0402 temperature, 0x0405 humidity, 0x0406 motion, 0x0500 alarm sensor, 0x0001 battery. Limits: only devices joined to this gateway, and sleeping ones only when they transmit. `zigbee_agent` also handles `gw/+/device`, `gw/+/devicejoined` and `gw/+/relays`, content not seen yet. `gwinfo` lists the devices heard this way; attribute 5 of cluster 0x0000 gives the model name if the device sends it. Messages with profile 0x0000 are network management in a different format.
- `broker/ping` arrives every 20 seconds ✅.
- **Wi-Fi drops in the kernel log** ✅: every line starts with the uptime in seconds, `<4>[7527162.060000] wlan0: Roaming...`. About 1.4 s later `realtek_cfg80211_add_key` shows that the connection is back. `gwinfo` measures the drops from these two; that on the device is ❓. There is no `/dev/kmsg` in the firmware 📦, so the log has to be read again each time.
- **Who replies through the hub** ✅: `basic_app` (32) and `mijia_automation` (16) do. `zigbee_gw` (4) receives the query but leaves `_to` out of its reply, so the hub passes it to the cloud client and not to us 📦 (seen in the emulator log). Bluetooth (2) and HomeKit (8) did not reply either, cause not checked ❓.
- **Zigbee chip data over MQTT** ✅ (channel 20, version `6.6.2-126.32_1.14`, transmit power 7; 8.0.2166 gave no reply): `zigbee_gw` itself asks with `{"cmd":"read","did":"lumi.0","id":N,"params":[{"res_name":"8.0.2024"}]}`: 8.0.2024 channel, 8.0.2080 version, 8.0.2012 transmit power, 8.0.2166 coordinator info. The request goes to `zigbee/recv`, the reply is `"cmd":"read_rsp"` with `results[]` on `zigbee/send`. `gwinfo` uses this.
- **Local miIO** ✅ does not answer `gwinfo` on 127.0.0.1 (0 of 24 queries, 0 properties): UDP 54321, token in `/data/miio/device.token` (16 raw bytes), did in `/data/miio/device.conf`.

### Routing in the hub 📦 (tested in the emulator, 2026-12-31)
- `_to` is a bit mask: every program whose address is in it gets a copy. Without `_to` the message goes to the cloud connection only. `register` with a key does not give a copy of events such as `_async.ble_event`.
- ⚠️ **Never bind an address that a stock program uses:** the later program takes all messages of the earlier one, which gets nothing even after the later one has left.
- `silabs_ncp_bt` sends a Bluetooth reading to `homekitserver` (8) and `mijia_automation` (16) only if they registered the device, and to the cloud without `_to`.

### Bluetooth readings on the way to the cloud ✅ (works on the device, 2026-12-31: one thermometer gives temperature and humidity, each arriving separately)
- `miio_agent` passes cloud messages to `miio_client` over plain TCP on 127.0.0.1:54322. Listening on `lo` with a packet socket gives the readings, already decrypted, without touching any stock program. The kernel has packet sockets (the firmware ships `tcpdump`). The same connection carries keys, so everything else must be dropped and never logged.
- Format: `_async.ble_event` with `dev.did`, `evt[].eid`, `evt[].edata` (hex, little-endian). Codes 🌐: 4100 temperature × 10, 4102 humidity × 10, 4106 battery, 4109 temperature and humidity. Newer devices such as pid 5860 📦: code = 0x4000 + service × 1024 + property: 0x4C01 temperature (float), 0x4C02 humidity, 0x4803 battery.
- The gateway sends a reading only when enough time has passed or the value has changed enough; the rules come from the cloud.
- `/tmp/central_service_lite.socket` is served by `central_lite`; `silabs_ncp_bt` is its client, so we cannot subscribe there.

### Tokens of Wi-Fi devices on the gateway 📦 ❓
`mijia_automation` keeps entries named `token-…` and `ip-…` in `/data/mijia_automation/db.unqlite` and asks the cloud for missing ones (`_sync.neighborDevInfo`), probably only for devices used in local rules. So the tokens may be readable on the gateway itself. On the device `grep -c token-` on this file gives 5 (2026-12-31), so such entries exist ✅; this counts lines, not devices. Only 1 distinct `token-` + 9 digits was found, and all 5 occurrences of `token-` belong to it; there is no `ip-` entry with 9 digits. So this database does not hold the tokens of the lamps, at most of one device; it may be the gateway itself ❓. Whether usable tokens are in them, and in what format, is unknown ❓.

### Properties of the user's Wi-Fi devices 🌐 (miot-spec.org; controlling the lamps works ✅ 2026-12-31, the plug was offline ❓)
It is not known whether the lamps accept these numbered properties locally or only the older Yeelight commands (`get_prop`, `set_power`, `set_bright`, `set_ct_abx`, `set_rgb`); `gwinfo` tries both.

| Model | Properties |
|---|---|
| `yeelink.light.color5` (3 pieces) | 2.1 on, 2.2 brightness 1–100, 2.3 colour temperature 1700–6500 K, 2.4 colour (RGB number), 2.5 mode |
| `yeelink.light.ceiling22` | 2.1 on, 2.2 brightness 1–100, 2.3 colour temperature 2600–6100 K, 2.4 mode: 1 day, 2 night |
| `cuco.plug.v2eur` | 2.1 on, 2.3 fault, 11.1 consumption, 11.2 power in W |

### Alarm mode and siren 📦
Property 3.1 only sets the mode (`set_arming_state` in `basic_app`); it does not start the siren. The siren gets `start_alarm` from `basic_app`, normally when a Mi Home rule triggers the alarm. 3.22 tells whether the alarm is sounding ❓.
Property 3.2 was 0 on 2026-12-30 and 2 on 2026-12-31, while 3.1 was 0 both times. Its meaning is unknown; it may be the last mode used (2 = away) ❓.

### Wi-Fi devices known by the gateway 📦 ❓
`mijia_automation` keeps a "local wifi list" and can control Wi-Fi devices itself over encrypted miIO (`WLAN device control`, `msgMD5CheckAesEncThenSend`). It gets the tokens from the cloud (`_sync.neighborDevInfo`, `update_neighbor_token`). On the device its counter shows 6 local devices, while only 4 Zigbee and Bluetooth devices are paired. `miIO.get_all_lan_devices` should list them; every form tried so far was refused with "invalid parameters" ✅: an empty list, `{}`, `{"device_list":[]}` and `""`. `miIO.get_all_rules` refused `{}` and `""` as well. The counter was still 6 on 2026-12-31. The user's account has exactly 6 other Wi-Fi devices (4 lamps, a plug, a camera), so these are probably the 6 ❓.

### Properties (siid.piid) 🌐 ❓
| Number | Meaning |
|---|---|
| 3.1 | alarm mode: 0 basic, 1 home, 2 away, 3 sleep |
| 3.9, 3.10, 3.11 | basic mode: delay (0–60 s), duration, volume (0–3) |
| 3.12–3.20 | the same for the home, away and sleep modes |
| 3.21, 3.22 | requested mode (HomeKit), alarm |
| 4.1 | button: 1, 2, 3 presses, 10 presses, 16 = held for 5 s, 21 = held for 10 s |
| 6.6 | night light |
| 7.1 | accidental removal protection |

⚠️ **Pressing the button 10 times quickly is a factory reset.**

### Promising message names 📦 ❓
Queries used by `gwinfo` ✅: `miIO.get_time_info`, `miIO.get_mijia_local_auto_ver`. Also answered, but with "invalid parameters": `miIO.get_all_rules`, `miIO.query_scene_timestamp`, `miIO.get_all_lan_devices`; the right parameters are unknown.
For later: `miIO.local_scene_run` (starts a rule), its parameters are unknown.
These may return keys, **do not query them**: `_sync.ble_mesh_ctl_appkey_get`, `_sync.ble_mesh_ctl_netkey_get`, `get_device_token`, `get_device_key`, `get_device_pincode`.

### Discovery check against the firmware 📦 (2026-12-30)
The file paths and both Bluetooth tables used by `gwinfo` match the firmware. Of its original 28 queries:
- **Not real messages**, the names only occur in log texts or library code: `get_arming_state`, `get_mem`, `get_delay`, `get_timer`, `get_time`.
- **Wrong name:** `get_hk_ver` is registered as `test.get_hk_ver` by `homekitserver`.

Both are fixed. `miIO.info`, `miIO.bind_stat`, `get_fw_ver` and `get_miio_client_ver` were removed: only `miio_client` handles them.

New in `gwinfo` (❓ unless marked ✅):
| Source | What it may give |
|---|---|
| `miIO.get_all_lan_devices` (`mijia_automation`) | Xiaomi devices on the network; may contain tokens |
| kernel log ✅ | works on the device; the Wi-Fi driver has messages such as `Deauthenticated by AP`, `Disassociated by AP`, `Associate to AP successfully` |
| `/var/log/miio_client.log` | `OFFLINE reason 10` gateway, `15` DNS, `20` internet, `30` cloud connection. Stock runs with `-l 4`, the least verbose level, and on the device it had 10 lines, none about the connection ✅ |
| `res_name` 8.0.2007 ✅, 8.0.2036 on `zigbee/send` 🌐 | link quality works on the device (180–228 of 255); the parent stayed empty; expected in `"cmd":"heartbeat"` messages (`params[].res_list[]`) |

### Real hardware discovery ✅📦
- `/dev` is misleading: the stock image contains ready-made nodes (`sda1`–`sda15`, `mmcblk0`…) without any such hardware. Sysfs (`/sys/bus/*/devices`, `/sys/class/*/*/device`) lists only what the kernel registered.
- On this chip most parts are described in the kernel by the board code, not detected electrically. A chip on I2C or a serial port without a driver does not show up; which program holds a port open (`/proc/PID/fd`) hints at what is behind it.
- Device interrupts over 87 days: serial lines 17, 46 and 47 are in use, both `i2c_designware` lines are at 0, so I2C (HomeKit chip) was not used through interrupts.
- Who uses what ✅: `silabs_ncp_bt` ttyS1 (Bluetooth chip), `Lumi_Z3GatewayHost` ttyS2 (Zigbee chip), `basic_gw` the buzzer, the LED and the button. ttyS0 has no user program (kernel console 🌐). Nothing holds the I2C buses or `mfi_cp` open.
- Serial errors over 87 days ✅: Bluetooth line 7 framing errors in 1.17 GB received; Zigbee line 1351 overruns (lost bytes) in 6.3 MB received. About 21 hours later the Zigbee line stood at 1387 (+36, while the average before was about 16 a day); cause unknown ❓. The Bluetooth line had no new errors.
- The only real probe for unknown chips would be an I2C bus scan. It talks to the chips, so `gwinfo` does not do it.

Further sources, not used yet ❓:
| Source | What it may give |
|---|---|
| `/proc/wlan0/sta_info`, `SS_Result`, `thermal` | Wi-Fi link details, scan results, chip temperature; the names are in the driver |
| `res_name` 8.0.2006 on `zigbee/send` 🌐 | chip temperature of a Zigbee device |
| `/data/zigbee/device.info`, `coordinator.info` | possibly signal, online state, firmware version, channel; the exact fields are unknown |
| `mesh_pdid_v3.product_name` | names of Mesh devices |
| mDNS `_miot-central._tcp` | Xiaomi central hub, searched for by `central_lite` |

## Zigbee
- Connected ✅: 2 × `lumi.sensor_switch` (Xiaomi WXKG01LM, round wireless button, battery powered). The live messages fit this type: separate press and release on cluster 0x0006
- Supported 📦: the programs contain about 340 `lumi.*` type names and 7 IKEA TRÅDFRI bulbs (E14, E27, GU10); descriptions: `/etc/zigbee_gw_conf/`
- MQTT, `zigbee/send` 🌐: `{"cmd":"report","did":"…","params":[{"res_name":"13.1.85","value":1}]}`

| res_name | Meaning |
|---|---|
| 13.1.85 | button: 1–4 presses, 16 long, 17 released, 128 many |
| 0.1.85, 0.2.85 | temperature × 100, humidity × 100 |
| 8.0.2008, 8.0.2001 | battery in mV, battery in % |

- Other brands need custom Zigbee firmware and ZHA or Zigbee2MQTT on a separate machine. The Zigbee part of Mi Home stops working in that case.

## Bluetooth
`/data/miio/mible_local.db` ✅ (110 kB, SQLite). Structure 📦:
- `gateway_authed_table(macpid, mac, pid, token, did, beaconkey)`: the MAC is byte-reversed
- `mesh_device_v3(did, mac, pdid, …)`, `mesh_pdid_v3(pdid, product_name)`

The user has two thermometers, both are in the database ✅:
- **LYWSD02MMC** (large, e-ink clock), stock firmware. Pid: 1115, 5860 or 9538. It cannot be reflashed over the air, only with a programmer.
- **LYWSD03MMC** (small), pvvx v59 firmware, advertising BTHome. The gateway is not expected to understand it; the `MIJIA` advertising type with the old bindkey may work.

## HomeKit 📦
Exposes: light (brightness, colour temperature), switch, curtain, motion, contact, water, smoke and light sensors, button, security system.

## Wi-Fi ✅
Drops every 90 minutes almost exactly (about 5403–5408 s after each reconnection) and comes back within 1–2 seconds. The kernel log says `Deauthenticated by AP` for some drops and `Roaming...` for the others, in the same rhythm. So the access point ends the connection, which points to a timer there (session or key lifetime), not to a weak signal. The group key is TKIP, so the router is in mixed WPA/WPA2 mode. WPA2 (AES only) is recommended. The setting responsible is not known yet. Unchanged on 2026-12-31.

## Encryption in hardware
- The CPU has no instructions for it: `/proc/cpuinfo` lists only `mips16`, no DSP ✅.
- The SoC has a crypto engine: the bootloader of an Aqara gateway with the same RTL8197F prints `Realtek Crypto Engine v0.1` 🌐 (niceboygithub/AqaraM1SM2fw issue 16).
- The stock 1.5.6 kernel seems to have no driver for it: its strings show only the software versions (`aes-generic`, `sha256-generic`), and the root has no `/dev/crypto` or `/dev/hwrng` 📦. `/dev/urandom` exists. A chip-bound key was not found ❓.
- `rcS` mounts `/data/miio` with eCryptfs (AES-128) unless it finds an old unencrypted folder. The passphrase files are in the read-only root (`/etc/ecryptfs-*`), so they come with the firmware image and protect little 📦.
- Argon2id on the gateway (`gwinfo --bench`, removed in 0.4.0) ✅: 2 MB, 3 passes 333 ms; 4 MB, 1 pass 234 ms; 4 MB, 3 passes 702 ms (used by `gwinfo`); 8 MB, 1 pass 489 ms; 8 MB, 3 passes 1426 ms. A stronger setting was considered and dropped with the user: whoever can copy the files is already on the network, where telnet has no password, and a longer password helps far more.
- `gwinfo` 0.3.x in `htop` ✅: 512 kB resident, 848 kB virtual, 0.0 % processor.

## From the source of XiaomiGateway3 🌐 (AlexxIT, commit 9d98b3a, read on 2026-12-31; not tried here)
- Zigbee buttons such as `lumi.sensor_switch` report `8.0.2008` (battery voltage in mV; it counts 2700 as 0 % and 3200 as 100 %), `8.0.9001` (battery low), `8.0.2001` (battery as sent) and `8.0.2006` (chip temperature). The battery level of a button was seen on the real device ✅ (2026-12-31, gwinfo 0.3.x).
- Battery Zigbee devices send a heartbeat about every 55 minutes; it calls them unavailable after 170 minutes. Bluetooth devices: keep-alive about every 20 minutes, unavailable after 65.
- `_sync.ble_keep_alive` lists `did` and `rssi` of the Bluetooth devices. `silabs_ncp_bt` contains the method name 📦; `gwinfo` 0.3.1 reads it on the same path as the readings ✅.
- Raw Zigbee messages (`gw/+/MessageReceived`) also carry `linkQuality` and `rssi`.
- Its normal rate of Zigbee overruns (`oe`) is 1 or 2 an hour.
- Router settings it calls important: fixed channel 1 to 11, 20 MHz width, WPA2, and answering the gateway's ping.
- The cloud tells the gateway how often to pass on Bluetooth readings (`_sync.ble_query_prod`, `upRule`): for temperature and humidity an interval of 180 to 600 s and a smallest change. This fits the 3 to 4 minutes the user waits for the first reading ❓.
- The key of a Bluetooth device (`beaconkey`, also called bindkey) comes from the cloud as well (`_sync.ble_query_dev_list`, valid for 1800 s); the gateway keeps a copy in `mible_local.db`. openmiio_agent stores these answers itself, so that Bluetooth works without internet.
- It does not control Wi-Fi devices, and it takes device tokens from the Xiaomi cloud after a login (captcha and a code by e-mail or SMS may be asked). It does not find them on the gateway.

## Open questions
- [x] The unlisted Xiaomi device on the network is probably a Mi Smart Clock: a device announces itself as `X04G-…`, which is that model 🌐. It runs Google Assistant and is not in the Mi Home device list.
- [x] `gwinfo` starts on the device, also as a service (0.4.0), and uses about 0.5 MB; LED, beeper, Zigbee, Bluetooth, logs and network scan work. Long-term stability is still open.
- [x] Local miIO does not answer on 127.0.0.1.
- [x] The beeper sounds through the stock `miio_agent`.
- [x] Two Bluetooth devices are paired: pid 5860 (LYWSD02MMC) and pid 1371 (LYWSD03MMC, probably an old entry, as it now runs pvvx). No Mesh devices.
- [x] Which messages and properties does it answer? See "Internal messages".
- [x] The Zigbee chip data can be read over MQTT, except 8.0.2166.
- [x] Switching the night light works.
- [ ] Does switching the alarm mode work?
- [x] Four Xiaomi lamps are on the network: three `yeelink.light.color5` and one ceiling light, `yeelink.light.ceiling22`. They answer the miIO greeting, but tell their type only with their token. There are also two Tuya (Smart Life) devices, known by their maker only.
- [x] The lamps can be controlled directly over the home network with their tokens.
- [ ] Can the gateway's own programs control them, without our having the tokens? See "Wi-Fi devices known by the gateway".

## 1.5.7_0001 (mod 20251016) compared to 1.5.6_0001 📦
Analysis only, based on the unpacked files and the strings in them (2026-12-30). The device runs 1.5.6.

| Part | Change |
|---|---|
| Bluetooth firmware (`.gbl`), `silabs_ncp_bt`, `Lumi_Z3GatewayHost_MQTT`, `mosquitto`, scripts | byte-identical |
| Kernel, `basic_app`, `basic_gw`, `zigbee_gw`, `miio_agent`, `homekitserver` | practically just a rebuild (date, version, path) |
| `mijia_automation` 1.6.1 → 1.6.3 | daylight saving time handling for timed rules, fixes to the Chinese workday calendar |
| `miio_client`, 2021 → 2024 release | new base library, more logging of offline causes, new Wi-Fi control messages |
| `central_lite` 1.1.0 → 1.1.2 | built-in certificate, reconnection |
| `zigbee_agent` | the code changed, but no string in it points to a new feature |

The mod's additions are unchanged. Every query name used by `gwinfo` also exists in 1.5.7. Conclusion: no reason to update for our purposes.

## Unpacking the firmware
```sh
sudo apt install squashfs-tools unzip binutils
git clone --depth 1 https://github.com/zvldz/mgl03_fw .tmp/fw/src
cd .tmp/fw && unzip -o src/firmware/custom/mgl03_1.5.6_0001_mod20231031/*.zip
python3 -c "import glob;d=open(glob.glob('root_*.bin')[0],'rb').read();open('root.sqsh','wb').write(d[d.find(b'hsqs'):])"
unsquashfs -no-xattrs -d rootfs root.sqsh
```

## Sources
- zvldz/mgl03_fw: firmware images and the mod
- AlexxIT/openmiio_agent, AlexxIT/XiaomiGateway3: internal protocols, device list
- serrj-sv/lumi.gateway.mgl03: UART recovery, board photo
- pvvx/ATC_MiThermometer: thermometer firmware
- miot-spec.org: property numbers of the lamps and the plug
