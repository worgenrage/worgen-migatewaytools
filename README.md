# worgen-migatewaytools

Small tools for the Xiaomi Multimode Gateway (`lumi.gateway.mgl03`) running modified firmware.

| Module | Purpose |
|---|---|
| [gwinfo](gwinfo/) | Lightweight, password-protected web page: control, devices, system status, discovery |

- [docs/FINDINGS.md](docs/FINDINGS.md): everything we know about the device so far
- [tests/](tests/): a fake gateway for testing without the real device

Unofficial project, not affiliated with Xiaomi or Aqara. Use at your own risk.
The device type names in `gwinfo/names.h` come from [AlexxIT/XiaomiGateway3](https://github.com/AlexxIT/XiaomiGateway3) (MIT licence, © 2020 AlexxIT).
