# worgen-migatewaytools

Small tools for the Xiaomi Multimode Gateway (`lumi.gateway.mgl03`) running modified firmware.

| Module | Purpose |
|---|---|
| [gwinfo](gwinfo/) | Lightweight, password-protected web page: control, devices, system status, discovery |

## gwinfo

One static binary of about 215 kB with the web page built in. It needs nothing else on the gateway and writes to flash only when you save a changed dashboard layout.

| Tab | What it does |
|---|---|
| Dashboard | LED colour, beeper, alarm mode, night light, Xiaomi lamps and plugs, thermometer readings, live button presses |
| System | memory, storage, Wi-Fi, running programs, restart |
| Discovery | what the gateway answers, hardware inventory, live MQTT messages, Zigbee signal, connection log, network scan, downloadable report |

**Status:** passes every test on a fake gateway and in a MIPS emulator. An earlier build also ran on a real gateway (LED, beeper, Zigbee, Bluetooth, logs, network scan, alarm state, night light, hardware walk, Zigbee chip, live messages). Switching the alarm mode, counting lost Zigbee messages and listing devices by their messages, controlling lamps and plugs, and thermometer readings have **not been confirmed there yet**.

### Requirements
- a `lumi.gateway.mgl03` with [zvldz's modified firmware](https://github.com/zvldz/mgl03_fw) (developed against 1.5.6_0001, mod 20231031)
- telnet access to the gateway (user `admin`, no password)
- a computer on the same network

### Installation in short
1. Download the test build from [gwinfo/test-binaries](gwinfo/test-binaries/), or build it yourself: `cd gwinfo && ./test.sh`
2. Copy it to `/data/bin/gwinfo` on the gateway.
3. Put a password into `/data/worgen-migatewaytools/gwinfo.pass`.
4. Optional, for lamps and plugs: list them in `/data/worgen-migatewaytools/gwinfo.devices`.
5. Start it and open `http://GATEWAY_IP:8090`.
6. Once it has proved stable, add it to `/data/run.sh` so that it starts after every reboot.

**Step-by-step guide with every command: [docs/INSTALL.md](docs/INSTALL.md)**

### Security
- Use it on your home network only and **never forward its port to the internet**. The page uses plain HTTP, and the gateway itself has telnet and MQTT open without a password.
- Choose a password that you do not use anywhere else.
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
