# Changelog

Each module has its own version. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), the numbers follow [Semantic Versioning](https://semver.org/).

## gwinfo 0.5.2 - 2027-01-02
Only the guides changed; the program works the same as 0.5.1.
### Changed
- README: how to tell whether gwinfo can be installed on your gateway, a quick start in five steps, and a more detailed part on the modified firmware and opening telnet
- Install guide: starts with finding the IP address (also in Mi Home) and logging in with telnet, says what you should see and what to do if the md5 differs; more troubleshooting

## gwinfo 0.5.1 - 2027-01-02
### Changed
- History: the devices are tabs next to each other instead of a drop-down list

## gwinfo 0.5.0 - 2027-01-02
### Added
- History page: temperature, humidity, battery level, signal strength and button presses as charts for 24 hours, 7 and 30 days, and a list of events: buttons and sensors, lamps and plugs switched on this page, restarts, Wi-Fi drops, devices that went silent. Lamps and plugs switched in the Mi Home app are not shown, because the gateway is not told about them
- The last 24 hours as a small chart on the card of each thermometer
- Download of the history as a CSV table
- Settings, History: what to keep, how much space it may take (5 MB at first; the oldest part is deleted), and deleting it
- The history is written to flash once an hour and when the program stops, so a power cut loses at most the last hour. It is not encrypted

## gwinfo 0.4.1 - 2026-12-31
### Changed
- The page is called Worgen-MiGatewayTools instead of "Gateway"
- Clearer message when the uploaded file is not a device list
- README: what the project is and is not, screenshots, only one file to copy

## gwinfo 0.4.0 - 2026-12-31
### Added
- Runs as a service with `gwinfo -d`: no `nohup`, redirection or `&` needed. A small second process starts it again if it crashes or hangs, with growing pauses of at most 5 minutes
- `--stop`, `--restart`, `--status` and `--help`; a second copy does not start
- Log in `/data/worgen-migatewaytools/gwinfo.log`: starts, faults with their place in the program, logins and wrong passwords, changes of the device list, lasting MQTT outage. At most two files of 64 kB; no passwords, tokens, device names or readings
- System page: how gwinfo is running, how often it was restarted and why, the log, and a button that restarts only gwinfo
- Buttons not heard for 170 minutes and thermometers not heard for 65 minutes are marked on the dashboard
- Battery level and signal strength of the buttons survive a restart of the program
- `run.sh` sample for starting at boot
- README: preparing the gateway, getting the tokens, supported devices, sources; licences of third-party parts in `THIRD_PARTY.md`

### Changed
- The program is 216 kB instead of 300 kB: no debug or unwind data, simpler number handling
- If `gwinfo.pass` is missing but there is a device list, a new password can only be set on the gateway, not on the page

### Removed
- `--bench`

## gwinfo 0.3.2 - 2026-12-31
### Added
- "Log out" button at the top of every page; it logs out only the browser you are using

### Changed
- Settings redesigned: a menu with Devices, Backups and Access, a device table with lamps and plugs separated from the rest, and a preview that takes the place of the table while you check an upload
- "Log out of every browser" moved from System to Settings, Access, and asks before it does so

### Fixed
- The name of the Dashboard tab was cut off on phones

## gwinfo 0.3.1 - 2026-12-31
### Added
- Battery level of the Zigbee buttons, worked out from the voltage they report about once an hour
- Signal strength of the Bluetooth thermometers, from the list the gateway sends about every 20 minutes

## gwinfo 0.3.0 - 2026-12-31
### Added
- Settings page: upload the token list saved by Xiaomi Cloud Tokens Extractor with a preview before saving, see the devices without their tokens, remove one, restore one of the last five backups, change the password
- The device list and its backups are encrypted (XChaCha20-Poly1305) with a random key that only the password opens (Argon2id). The password itself is no longer stored
- First start in the browser: choose the password there instead of writing a file
- A progress bar while the gateway works on a password
- `--bench` measures how long a login takes on the gateway

### Changed
- `gwinfo.pass` and `gwinfo.devices` from earlier versions are converted at the first start; the password stays the same. **Earlier versions cannot read the converted files**, so save a copy before updating if you may want to go back
- Up to 128 devices instead of 32
- Thermometer readings survive a restart of the program, though not of the gateway
- Logging out of every browser also removes the tokens from memory

## gwinfo 0.2.1 - 2026-12-31
### Changed
- The latest event stays visible in a bar at the bottom of the window; clicking it opens the last thirty

### Fixed
- A damaged `gwinfo.layout` no longer keeps the dashboard from loading; the original layout is shown, as when the file is missing

## gwinfo 0.2.0 - 2026-12-31
### Added
- Edit mode on the dashboard: move cards and whole groups with a mouse, a finger or the arrow buttons, and hide or show cards. The layout is saved in `/data/worgen-migatewaytools/gwinfo.layout`, so every browser shows the same
- The icon of a lamp shows the colour of its light

### Changed
- Wider dashboard with groups: lights, plugs, sensors, buttons, and the gateway's own controls beside them
- Devices that cannot be reached are smaller and go to the end of their group; a group with none reachable goes last

### Fixed
- A lamp in white mode no longer shows its last colour as if it were in use
- Autodiscovery names the Mi Smart Clock and no longer suggests that Google Cast devices can be controlled with a Mi Home key

## gwinfo 0.1.0 - 2026-12-31
First numbered version. It passes every test on a fake gateway and in a MIPS emulator. What has been confirmed on a real gateway is listed in [gwinfo/CLAUDE.md](gwinfo/CLAUDE.md).

### Added
- Dashboard: LED colour, beeper, alarm mode, night light, live button presses
- Lamps and plugs: `yeelink.light.color5`, `yeelink.light.ceiling22` and `cuco.plug.v2eur` can be controlled directly over the home network, listed in `gwinfo.devices`
- Readings of Bluetooth thermometers, taken from what the gateway sends to Mi Home
- Names from the device list for buttons and thermometers
- Autodiscovery, detailed tests and a downloadable report with secrets masked
- System page: memory, storage, Wi-Fi, radio chips, running programs, restart
- Login with a password
- Version number on the page and with `--version` or `-v`

### Changed
- Settings moved from `/data` to `/data/worgen-migatewaytools/`. `gwinfo.pass` has to be moved there by hand, see [docs/INSTALL.md](docs/INSTALL.md#updating)
