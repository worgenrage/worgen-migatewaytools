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
- **Our choice:** programs in `/data/bin/`, the password in `/data/<module>.pass`, startup from `/data/run.sh`. See [INSTALL.md](INSTALL.md).
- `/data` is UBIFS on its own partition (mtd10), mounted with `sync`. If mounting fails, `rcS` may reformat it. `/tmp` and `/var` are in RAM.
- `/data/miio` may be an encrypted (ecryptfs) mount, so do not put anything there.
- `factory_reset.sh` deletes everything in `/data` except names containing `ble_info`, `mount_ok`, `passwd`, `shadow` or `hw_setting`, then restores a few stock files. `network_reset.sh` only deletes stock files.

## Internal messages
Addresses in `miio_agent` 🌐 (openmiio_agent): 1 `basic_gw`, 2 Bluetooth, 4 Zigbee, 8 HomeKit, 16 automation, 32 `basic_app`, 128 central.

- **Beeper** ❓: `{"id":1,"_to":1,"method":"local.status","params":"start_alarm,SECONDS,1-3"}`, to stop: `stop_alarm`. Sound patterns in the firmware 📦: `alarm_long_one`, `alarm_short_one`, `alarm_short_two`.
- **Local miIO** ❓: UDP 54321, token in `/data/miio/device.token` (16 raw bytes), did in `/data/miio/device.conf`.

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
Queries, tried one by one by `gwinfo`: `miIO.info`, `miIO.get_all_rules`, `miIO.get_mijia_local_auto_ver`, `miIO.ble_gateway_state`, `miIO.ble_gateway_version`, `get_arming_state`, `get_zigbee_channel`, `get_transmit_power`, `get_device_list` and others.
For later: `miIO.local_scene_run` (starts a rule), its parameters are unknown.
These may return keys, **do not query them**: `_sync.ble_mesh_ctl_appkey_get`, `_sync.ble_mesh_ctl_netkey_get`, `get_device_token`, `get_device_key`, `get_device_pincode`.

### Discovery check against the firmware 📦 (2026-12-30)
The file paths and both Bluetooth tables used by `gwinfo` match the firmware. Of its original 28 queries:
- **Not real messages**, the names only occur in log texts or library code: `get_arming_state`, `get_mem`, `get_delay`, `get_timer`, `get_time`.
- **Wrong name:** `get_hk_ver` is registered as `test.get_hk_ver` by `homekitserver`.

Both are fixed. New in `gwinfo`, none confirmed on the device yet ❓:
| Source | What it may give |
|---|---|
| `miIO.get_all_lan_devices` (`mijia_automation`) | Xiaomi devices on the network; may contain tokens |
| kernel log | the Wi-Fi driver has messages such as `Deauthenticated by AP`, `Disassociated by AP`, `Associate to AP successfully` |
| `/var/log/miio_client.log` | `OFFLINE reason 10` gateway, `15` DNS, `20` internet, `30` cloud connection. Stock runs with `-l 4`, the least verbose level, so it may be nearly empty |
| `res_name` 8.0.2007, 8.0.2036 on `zigbee/send` 🌐 | link quality, parent device; expected in `"cmd":"heartbeat"` messages (`params[].res_list[]`) |

Further sources, not used yet ❓:
| Source | What it may give |
|---|---|
| `/proc/wlan0/sta_info`, `SS_Result`, `thermal` | Wi-Fi link details, scan results, chip temperature; the names are in the driver |
| `res_name` 8.0.2006 on `zigbee/send` 🌐 | chip temperature of a Zigbee device |
| `/data/zigbee/device.info`, `coordinator.info` | possibly signal, online state, firmware version, channel; the exact fields are unknown |
| `mesh_pdid_v3.product_name` | names of Mesh devices |
| mDNS `_miot-central._tcp` | Xiaomi central hub, searched for by `central_lite` |

## Zigbee
- Connected ✅: 2 × `lumi.sensor_switch` (Xiaomi WXKG01LM button)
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

❓ We do not know whether any device is paired. The user has two thermometers:
- **LYWSD02MMC** (large, e-ink clock), stock firmware. Pid: 1115, 5860 or 9538. It cannot be reflashed over the air, only with a programmer.
- **LYWSD03MMC** (small), pvvx v59 firmware, advertising BTHome. The gateway is not expected to understand it; the `MIJIA` advertising type with the old bindkey may work.

## HomeKit 📦
Exposes: light (brightness, colour temperature), switch, curtain, motion, contact, water, smoke and light sensors, button, security system.

## Wi-Fi ✅
Drops about every 90 minutes and comes back within 1–2 seconds. The group key is TKIP, so the router is in mixed WPA/WPA2 mode. WPA2 (AES only) is recommended. The cause of the drops is unknown.

## Open questions
- [ ] Does `gwinfo` start and stay stable on the device? How much memory does it use?
- [ ] Does local miIO answer with the token?
- [ ] Does the beeper sound through the stock `miio_agent`?
- [ ] Is there a Bluetooth or Mesh device in the database?
- [ ] Which messages and properties does it answer?
- [ ] Are there LED lamps on the network (Yeelight or miIO)?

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
