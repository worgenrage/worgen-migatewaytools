# Changelog

Each module has its own version. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), the numbers follow [Semantic Versioning](https://semver.org/).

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
