# Worgen-MiGatewayTools

**A small Mi Home of your own, running on the Xiaomi Multimode Gateway itself.** Open the gateway's address in a browser and control its light, siren and alarm mode, your Xiaomi lamps and plugs, and see your thermometers and wireless buttons, with their history as charts. Once it is set up it needs no app, no cloud, no Home Assistant and no extra computer: one file of about 250 kB on the gateway serves the whole page.

![Dashboard on a real gateway](docs/images/dashboard-live.jpg)
*The dashboard on a real gateway*

**It does not replace Mi Home.** Adding devices, automations and firmware stay in the app, only [some models](#supported-devices) can be controlled, and it works on your home network only. Mi Home keeps working next to it.

**It cannot be installed on a gateway as it comes from the shop:** it needs a `lumi.gateway.mgl03` with [modified firmware](#preparing-the-gateway). [Can I install it?](#can-i-install-it) · [Quick start](#quick-start)

| Dark mode | On a phone |
|---|---|
| <img src="docs/images/dashboard-dark.png" width="620" alt="Dashboard in dark mode"> | <img src="docs/images/phone.png" width="217" alt="Dashboard on a phone"> |

| History |
|---|
| <img src="docs/images/history.png" width="860" alt="History page with temperature and humidity charts"> |

| Settings | System |
|---|---|
| <img src="docs/images/settings.png" width="420" alt="Settings page with the device list"> | <img src="docs/images/system.png" width="420" alt="System page with status, programs and log"> |

*These five were taken with made-up devices and data.*

## What it does
The program is called `gwinfo`. It writes to flash only when you save something (the dashboard layout, the device list, the password or the history settings), plus a small log of faults and logins, and the history once an hour (at most 5 MB unless you change it).

| Tab | What it does |
|---|---|
| Dashboard | LED colour, beeper, alarm mode, night light, Xiaomi lamps and plugs, thermometer readings with signal strength, button batteries, live button presses |
| History | charts of temperature, humidity, battery, signal and button presses for 24 hours, 7 and 30 days; a list of events; download as a CSV table. Lamps and plugs switched in the Mi Home app are not shown, because the gateway is not told about them |
| System | memory, storage, Wi-Fi, running programs, state and log of gwinfo, restart |
| Settings | upload the token list, see and remove devices, backups, password, what the history keeps |
| Discovery | what the gateway answers, hardware inventory, live MQTT messages, Zigbee signal, connection log, network scan, downloadable report |

**Status:** passes every test on a fake gateway and in a MIPS emulator. It also runs on a real gateway, where these are confirmed: LED, beeper, night light, reading the alarm mode, live button presses, logs, network scan and hardware inventory, controlling lamps, thermometer readings, the editable dashboard, uploading the device list and its encryption, button batteries, starting as a service, and the history with button presses, which also survives an update. Switching the alarm mode, counting lost Zigbee messages, listing devices by their messages, controlling a plug, restoring a backup, changing the password, the automatic restart after a fault and automatic start at boot have **not been confirmed there yet**, and neither have Wi-Fi drops in the history and its CSV download.

## Can I install it?
| You need | How to check |
|---|---|
| Xiaomi Multimode Gateway, model `lumi.gateway.mgl03` | the label on it says `ZNDMWG03LM` (China), `ZNDMWG02LM` or `YTC4044GL` (Europe). Not for the Multimode Gateway 2 or the Aqara hubs |
| [zvldz's modified firmware](https://github.com/zvldz/mgl03_fw) on it | log in with telnet, as in steps 1 and 2 below: the greeting shows the version and the mod, for example `1.5.6_0001 #20231031`. That is the one we develop and use; others have not been tried |
| A computer on the same network | with a telnet client, for example [PuTTY](https://www.chiark.greenend.org.uk/~sgtatham/putty/latest.html) on Windows |
| For lamps and plugs only: their tokens | [Getting the tokens](#getting-the-tokens). This can wait until everything else works |

Where you are now:

| What happens when you log in with telnet | What to do |
|---|---|
| The greeting shows a firmware version and a mod number | go on with the [Quick start](#quick-start) |
| You get in, but there is no such greeting | telnet is open, the modified firmware is missing: [Preparing the gateway](#preparing-the-gateway), step 2 |
| The connection is refused, or it asks for a password | the gateway is not ready: [Preparing the gateway](#preparing-the-gateway), from step 1 |

## Quick start
For a gateway that already has the modified firmware. [docs/INSTALL.md](docs/INSTALL.md) has the same steps in more detail.

**1. Find the gateway's IP address.** Look in the device list of your router, or in Mi Home, where it is rather hidden: open the gateway, tap **…** in the upper right corner, then **Additional settings** → **Network info**. The names may differ a little between versions of the app. The address looks like `192.168.1.20`. In the router, reserve this address for the gateway, so that it does not change later.

**2. Log in with telnet.** In PuTTY enter the address, choose the connection type **Telnet** (not SSH) with port `23`, then Open. Elsewhere: `telnet GATEWAY_IP`. The user is `admin`, there is no password. The greeting also shows the gateway's token and key: do not share that part.

**3. Download the program**, in the telnet window:
```sh
mkdir -p /data/bin
U=https://github.com/worgenrage
U=$U/worgen-migatewaytools
U=$U/releases/latest/download
curl -k -L -o /data/bin/gwinfo.new $U/gwinfo
md5sum /data/bin/gwinfo.new
```
Compare the result with the md5 in the description of the [latest release](https://github.com/worgenrage/worgen-migatewaytools/releases/latest). If it differs, do not start the program, download it again.

**4. Start it**, if the md5 is the same:
```sh
chmod +x /data/bin/gwinfo.new
mv /data/bin/gwinfo.new /data/bin/gwinfo
/data/bin/gwinfo -d
```
You should see `gwinfo … is running as a service, process …`. You can close telnet now.

**5. Open `http://GATEWAY_IP:8090`** in a browser and choose a password right away.

The LED, the siren, the buttons and the thermometers work from here. Optional, later:
- lamps and plugs: [get their tokens](#getting-the-tokens) and upload them on the Settings page
- after a reboot or a power cut the program has to be started again with `/data/bin/gwinfo -d`. Once it has run well for a few days, [let it start by itself](docs/INSTALL.md#5-start-it-at-every-boot)
- [updating](docs/INSTALL.md#updating), [removing](docs/INSTALL.md#removing), [troubleshooting](docs/INSTALL.md#troubleshooting)

| Command | What it does |
|---|---|
| `gwinfo -d` | runs as a service, restarts itself after a fault |
| `gwinfo --status`, `--stop`, `--restart` | state, stop, restart |
| `gwinfo` | runs in the terminal, Ctrl+C stops it |

## Preparing the gateway
**Skip this if the telnet greeting already shows a mod number.**

The modified firmware is the official one with additions. `gwinfo` relies on three of them: telnet, an MQTT broker that is always there, and `/data/run.sh`, which is started at boot. Mi Home keeps working. It is made by others, not by this project, and the steps below lead to their guides.

> **Before you begin:** flashing is at your own risk; a wrong file or a power cut can make the gateway unusable. Do not update the gateway in Mi Home first, because newer stock firmware is harder to open. After a big jump between versions a factory reset may be needed, which removes your paired devices.

**1. Open telnet on the stock firmware.** Look up the gateway's firmware version in Mi Home; the way in depends on it, according to [XiaomiGateway3](https://github.com/AlexxIT/XiaomiGateway3#supported-firmwares):

| Firmware now | Way in | You need |
|---|---|---|
| 1.5.4 or older | with Home Assistant: add the gateway to the XiaomiGateway3 integration. Without it: [one command from a computer](https://gist.github.com/zvldz/1bd6b21539f84339c218f9427e022709#soft-hack-to-open-telnet) | the gateway's IP address and token ([how to get it](#getting-the-tokens); the gateway is on the same list) |
| 1.5.5 or newer, but shipped with 1.4.6 or older, or already used with XiaomiGateway3 | [button method](https://github.com/AlexxIT/Blog/issues/13): a pattern of presses. **Ten presses in a row reset the gateway** | nothing else |
| 1.5.5 or newer, never used with XiaomiGateway3 | opening the case and connecting to the serial port ([UART](https://github.com/AlexxIT/XiaomiGateway3/issues/1057)) | a USB serial adapter and some practice |

Then try to log in with telnet, as in steps 1 and 2 of the [Quick start](#quick-start).

**2. Install the modified firmware** by following ["The easy way" in zvldz's guide](https://github.com/zvldz/mgl03_fw/tree/main/firmware#the-easy-way). It is done in telnet, the gateway needs internet access, and the script asks which version to install. Choose `mgl03_1.5.6_0001_mod20231031` if you want the version we use. Do not unplug the gateway until it has restarted.

**3. Check it.** Log in with telnet again: the greeting now shows the version and the mod number. Check in Mi Home that your devices still work, then go on with the [Quick start](#quick-start).

**4. Do not update from Mi Home afterwards.** The stock firmware would replace the modified one, and telnet and automatic start would be gone.

## Getting the tokens
Every Xiaomi Wi-Fi device has a 32-digit token, and it only obeys commands made with it. `gwinfo` needs the tokens for **lamps and plugs**. The gateway's own functions, the buttons and the thermometers work without any; for those the list only supplies the names you gave them in Mi Home.

The recommended tool is **[Xiaomi Cloud Tokens Extractor](https://github.com/PiotrMachowski/Xiaomi-cloud-tokens-extractor)** (MIT licence). It logs in to your Xiaomi account and lists all your devices.

1. Start it on your computer, not on the gateway:
   - Windows: download and run [token_extractor.exe](https://github.com/PiotrMachowski/Xiaomi-cloud-tokens-extractor/releases/latest/download/token_extractor.exe)
   - any system with Python 3:
     ```sh
     wget https://github.com/PiotrMachowski/Xiaomi-cloud-tokens-extractor/releases/latest/download/token_extractor.zip
     unzip token_extractor.zip && cd token_extractor
     pip3 install -r requirements.txt
     python3 token_extractor.py
     ```
2. Log in with the account you use in Mi Home, by password or QR code. With the QR code you do not have to type your password into the tool.
3. Choose the server region your Mi Home uses (`de` for most of Europe), or leave it empty to search all of them.
4. Copy the list from the window into a text file, for example `devices.txt`. One device looks like this:
   ```
   NAME: Bedroom lamp
   ID: 123456789
   IP: 192.168.1.50
   TOKEN: 32 hexadecimal digits
   MODEL: yeelink.light.color5
   ```
   Do not use the tool's `-o` option for this: it writes JSON, which `gwinfo` does not read.
5. In `gwinfo` open **Settings**, choose the file, check the preview and save. The list is encrypted on the gateway.
6. Delete `devices.txt` or keep it somewhere safe. **Whoever has a token and is on your network can control that device.**

If it does not work: use the QR code, look for the confirmation e-mail among the spam, turn off ad blocking (Pi-hole, AdGuard) for the time being, or wait a day, because Xiaomi limits the number of codes per day. A device gets a new token when it is added to Mi Home again; then upload a fresh list.

Other ways, if this one fails. Write their results into a text file in the form above:
- [XiaomiGateway3](https://github.com/AlexxIT/XiaomiGateway3#obtain-mi-home-device-token): shows the tokens of every device in its settings, if you have Home Assistant
- [python-miio](https://github.com/rytilahti/python-miio): `miiocli cloud`

## Supported devices
| Device | What works |
|---|---|
| `yeelink.light.color5` | on/off, brightness, white and coloured light |
| `yeelink.light.ceiling22` | on/off, brightness, white light, night light |
| `cuco.plug.v2eur` | on/off, power used (not yet tried on a real plug) |
| Zigbee buttons paired with the gateway (tried: `lumi.sensor_switch`) | presses, battery, signal strength |
| Xiaomi Bluetooth thermometers with stock firmware, added in Mi Home (tried: LYWSD02MMC) | temperature, humidity, signal strength, battery if reported. Not with the pvvx or BTHome firmware |

Other devices in the list are shown on the Settings page but cannot be controlled yet.

## Security
- Use it on your home network only and **never forward its port to the internet**. The page uses plain HTTP, and the gateway itself has telnet and MQTT open without a password.
- Choose a password that you do not use anywhere else. It is not stored. It opens the key that encrypts the device list and its backups (Argon2id and XChaCha20-Poly1305 from [Monocypher](https://monocypher.org)).
- The history is not encrypted. It holds no names or tokens, but it shows when a button was pressed. It can be switched off or deleted in Settings.
- The encryption protects the stored files, not the running program: telnet on the gateway needs no password.
- Tokens and keys are masked by default, but do not publish the downloaded report: it still contains addresses and device IDs.

## Documentation
- [CHANGELOG.md](CHANGELOG.md): what changed in each version
- [docs/INSTALL.md](docs/INSTALL.md): installing, starting at boot, updating, removing, troubleshooting
- [docs/FINDINGS.md](docs/FINDINGS.md): everything we know about the device so far
- [gwinfo/CLAUDE.md](gwinfo/CLAUDE.md): how the program works, its API, building and testing
- [LICENSE](LICENSE): MIT
- [THIRD_PARTY.md](THIRD_PARTY.md): code and data from others, with their licences
- [gwinfo/](gwinfo/): the source code
- [tests/](tests/): a fake gateway for testing without the real device

## Sources and thanks
Part of the program, with licences in [THIRD_PARTY.md](THIRD_PARTY.md):
- [Monocypher](https://monocypher.org) by Loup Vaillant: encryption
- [XiaomiGateway3](https://github.com/AlexxIT/XiaomiGateway3) by AlexxIT: device type names
- [musl](https://musl.libc.org) and [Zig](https://ziglang.org): C library and compiler
- [IEEE](https://standards-oui.ieee.org/): makers by MAC address

Not included, but this project builds on them or refers to them:
- [mgl03_fw](https://github.com/zvldz/mgl03_fw) by zvldz: the modified firmware and its guide, and the [telnet instructions](https://gist.github.com/zvldz/1bd6b21539f84339c218f9427e022709)
- [XiaomiGateway3](https://github.com/AlexxIT/XiaomiGateway3) and [openmiio_agent](https://github.com/AlexxIT/openmiio_agent) by AlexxIT: how the gateway's own programs talk to each other, and the table of ways to open telnet
- [Xiaomi Cloud Tokens Extractor](https://github.com/PiotrMachowski/Xiaomi-cloud-tokens-extractor) by Piotr Machowski: getting the tokens
- [python-miio](https://github.com/rytilahti/python-miio): another way to get the tokens
- [lumi.gateway.mgl03](https://github.com/serrj-sv/lumi.gateway.mgl03) by serrj-sv: hardware documents and recovery

## Licence
Open source under the [MIT License](LICENSE): you may use, change and share it, also commercially, as long as the copyright notice stays with it. The parts from others keep their own licences, all of them compatible with this; see [THIRD_PARTY.md](THIRD_PARTY.md) and pass both files on with the program.

## Disclaimer
Unofficial project, not affiliated with Xiaomi, Aqara or the authors above. Xiaomi, Mi Home, Yeelight and Aqara are trademarks of their owners. Use at your own risk.
