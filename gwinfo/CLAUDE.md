# gwinfo

Lightweight web page for the gateway, on port 8090 by default. Shared knowledge and prohibitions are in the main `CLAUDE.md`.

**Status:** builds up to 7933071 ran on the real device: LED, beeper, Zigbee, Bluetooth, logs, network scan, reading properties through the internal hub the hardware walk, asking the Zigbee chip, the serial error counters, switching the night light and live messages are confirmed. Switching the alarm mode, counting lost messages and listing devices by their messages **have not been confirmed on the device yet**.

## Files
- `gwinfo.c`: the whole program, one thread, one process, `poll()`
- `index.html`: the UI, gzipped into the binary at build time (`page.h`, generated)
- `names.h`: type names (Zigbee model or Bluetooth pid → name)
- `test-binaries/`: prebuilt MIPS binary and its md5 for trying out; refresh both only from a build that passed both tests
- `build.sh`: MIPS build, `test.sh`: test with the fake gateway

## Build and test
```sh
pip install ziglang          # in a venv if needed
sudo apt install gcc curl mosquitto mosquitto-clients qemu-user-static
./test.sh          # native, with memory checking
MIPS=1 ./test.sh   # the release binary in an emulator
# they can run at the same time: sh build.sh, then both with NOBUILD=1
```
Both must pass before a release. `gwinfo` and the tests must never change the machine they run on. **Never run the stock firmware programs with root rights on a live machine:** `basic_app` or `zigbee_gw` sets the system clock (it happened on 2026-12-30). All temporary files go into the project's `.tmp/` folder.

## Principles, do not break these
- Never writes to flash.
- **Password:** read at startup from the first line of `/data/gwinfo.pass` (8–126 bytes); it never goes into the code or the repo. Without that file nobody can log in. Without login only the start page and `/do/login` are available.
- The session key lives in memory only, so a restart requires a new login. After a wrong password there is a 2-second wait.
- Masking: by field name (`mask()`) and by appearance (`shape()`: long hex or base64). `t=1` also returns the original, but only the masked version may go into the downloaded report.
- Plain-text logs go through `redact_line()`: everything after a suspicious word is masked, even harmless text.
- When nobody is viewing the page, it does no work. Watching MQTT `#` stops by itself after 15 seconds.
- Changes require `POST` and the `X-Gw: 1` header. The page can only be addressed by IP.
- Only the queries in `Q[]`, the property reads and the actions in `act()` may go out to the internal hub (`hub()`), never a freely typed command.
- All external text goes through `J()`, and hub and MQTT content also through `redact()` (including lists, objects and JSON embedded in strings).
- `run()` runs fixed commands only; user input must not get into it.
- The token is never read: the stock programs are asked through `/tmp/miio_agent.socket`, not over miIO.
- Over MQTT only the four fixed `read` requests in `RN[]` may be sent.
- The hardware walk only reads what the kernel maintains (sysfs, procfs). No I2C scan, no writing to a bus.
- Siren: at most 1 second per click. Changing the alarm mode and restarting ask for confirmation.

## Look of the page
The drawing of the gateway in the header glows in the real LED colour; that is the only showpiece, keep the rest quiet. No outside fonts, images or scripts. Check changes in light and dark mode and at 375 px width.

## API
| Path | Content |
|---|---|
| `GET /a/sys`, `/a/wifi`, `/a/procs` | system (with the LED state read back from the pins, -1 if unknown), Wi-Fi, processes |
| `GET /a/zb`, `/a/ble` | Zigbee devices; Bluetooth and Mesh devices |
| `GET /a/live?v=N` | Zigbee events after number N |
| `GET /a/ctl` | alarm and night light state |
| `GET /a/methods`, `/a/ask?v=I` | list of queries, try one |
| `GET /a/probe?v=SIID` | 30 properties of a service |
| `GET /a/hw`, `/a/sniff`, `/a/lan`, `/a/aps` | hardware inventory, live MQTT, network, Wi-Fi networks |
| `GET /a/walk` | what the kernel found: buses, devices and their drivers, GPIO controllers, serial ports, memory map, which program holds which device |
| `GET /a/radio`, `?v=1` | channel, version, transmit power and info of the Zigbee chip; `v=1` sends the read requests to `zigbee/recv`, the answers arrive later |
| `GET /a/link` | per Zigbee device since startup: link quality and parent (heartbeats), signal strength (every report), received and probably lost messages (holes in the numbering of `gw/+/MessageReceived`), clusters used, model stated by the device; `heard` is 1 if a raw message arrived |
| `GET /a/log?v=0,1` | connection-related lines of the kernel log or `/var/log/miio_client.log` |
| `/a/ask`, `/a/sniff`, `/a/log` + `t=1` | the original text next to the masked one (`t` field) |
| `POST /do/login` (`X-Pw` header), `/do/logout` | log in, log out of every browser |
| `POST /do/led?v=0..7` | bits: 1 red, 2 green, 4 blue |
| `POST /do/beep?v=0..3`, `/do/arm?v=0..3`, `/do/night?v=0,1`, `/do/reboot?v=1` | beeper, alarm mode, night light, restart |

Options: `-p` web port, `-r` root folder for testing, `-i` interface, `-q` MQTT port.

## Next step
The user installs it, runs the Discovery tab and reports the result. Update the "Open questions" section of `docs/FINDINGS.md` based on that.

## Known minor issue
The "No MQTT connection" message stays on screen after the connection returns, until you switch tabs.
