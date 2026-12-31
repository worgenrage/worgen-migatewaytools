# worgen-migatewaytools

Small tools for the Xiaomi Multimode Gateway (`lumi.gateway.mgl03`) running modified firmware.

| Module | Purpose |
|---|---|
| [gwinfo](gwinfo/) | Lightweight, password-protected web page: control, devices, system status, discovery |

## gwinfo

One static binary of about 300 kB with the web page built in. It needs nothing else on the gateway and writes to flash only when you save something: the dashboard layout, the device list or the password.

| Tab | What it does |
|---|---|
| Dashboard | LED colour, beeper, alarm mode, night light, Xiaomi lamps and plugs, thermometer readings with signal strength, button batteries, live button presses |
| System | memory, storage, Wi-Fi, running programs, restart |
| Settings | upload the token list, see and remove devices, backups, password |
| Discovery | what the gateway answers, hardware inventory, live MQTT messages, Zigbee signal, connection log, network scan, downloadable report |

**Status:** passes every test on a fake gateway and in a MIPS emulator. An earlier build also ran on a real gateway (LED, beeper, Zigbee, Bluetooth, logs, network scan, alarm state, night light, hardware walk, Zigbee chip, live messages). Controlling lamps, thermometer readings and the editable dashboard are confirmed as well. Switching the alarm mode, counting lost Zigbee messages, listing devices by their messages, controlling a plug, and everything new in 0.3.0 (Settings, encryption) have **not been confirmed there yet**.

### Requirements
- a `lumi.gateway.mgl03` with [zvldz's modified firmware](https://github.com/zvldz/mgl03_fw) (developed against 1.5.6_0001, mod 20231031)
- telnet access to the gateway (user `admin`, no password)
- a computer on the same network

### Installation in short
1. Download the test build from [gwinfo/test-binaries](gwinfo/test-binaries/), or build it yourself: `cd gwinfo && ./test.sh`
2. Copy it to `/data/bin/gwinfo` on the gateway.
3. Start it, open `http://GATEWAY_IP:8090` and choose a password.
4. Optional, for lamps and plugs: upload your token list on the Settings page.
5. Once it has proved stable, add it to `/data/run.sh` so that it starts after every reboot.

**Step-by-step guide with every command: [docs/INSTALL.md](docs/INSTALL.md)**

### Security
- Use it on your home network only and **never forward its port to the internet**. The page uses plain HTTP, and the gateway itself has telnet and MQTT open without a password.
- Choose a password that you do not use anywhere else. It is not stored. It opens the key that encrypts the device list and its backups (Argon2id and XChaCha20-Poly1305 from [Monocypher](https://monocypher.org)).
- The encryption protects the stored files, not the running program: telnet on the gateway needs no password.
- Tokens and keys are masked by default, but do not publish the downloaded report: it still contains addresses and device IDs.

## Documentation
- [CHANGELOG.md](CHANGELOG.md): what changed in each version
- [docs/INSTALL.md](docs/INSTALL.md): installing, starting at boot, updating, removing, troubleshooting
- [docs/FINDINGS.md](docs/FINDINGS.md): everything we know about the device so far
- [gwinfo/CLAUDE.md](gwinfo/CLAUDE.md): how the program works, its API, building and testing
- [tests/](tests/): a fake gateway for testing without the real device

## Disclaimer
Unofficial project, not affiliated with Xiaomi or Aqara. Use at your own risk.
The device type names in `gwinfo/names.h` come from [AlexxIT/XiaomiGateway3](https://github.com/AlexxIT/XiaomiGateway3) (MIT licence, © 2020 AlexxIT).
