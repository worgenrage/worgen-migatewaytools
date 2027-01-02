# Ideas

Possible directions, nothing here is promised or started. Sizes are estimates, and what depends on the device has not been tried unless [FINDINGS.md](FINDINGS.md) says so.

## Direction
- **Everything runs on the gateway.** No Home Assistant, no other server needed to see the data and the charts.
- Home Assistant integration is not a goal: [XiaomiGateway3](https://github.com/AlexxIT/XiaomiGateway3) already does that well. For the same reason no MQTT output is planned.
- A separate website on a real server may come later. The gateway would send data to it; nothing would connect to the gateway from outside.

Most ideas build on one of three parts: **history** (what happened), **rules** (what to do) and **output** (notifications, push).

## 1. History
In `gwinfo` 0.5.0: storage, charts, event list, CSV download. Still ideas: battery forecast, summaries, mould warning, freezer watch, internet outages, Zigbee signal quality over time.

What was planned:
- Store temperature, humidity, battery levels and button presses on the gateway; charts for 24 hours, 7 and 30 days; CSV download.
- Space: about 1.7 MB a year per thermometer at one reading every 5 minutes and 8 bytes per record. Buttons need far less.
- Flash wear: `/data` is mounted with `sync`, so collect in memory and write once an hour. A power cut loses at most the last hour; write before a planned restart.
- One file a month, a total limit (for example 5 MB), the oldest is deleted first.
- The data key is not available after a restart until somebody logs in, so the history would not be encrypted. Button presses show when somebody is at home, so storing them must be optional.
- Every record gets a sequence number, so the same store can later serve as the queue for sending.
- Built on it: battery forecast, daily and weekly summary, mould warning from the dew point, freezer watch, log of Wi-Fi and internet outages, Zigbee signal and lost messages over time.

## 2. Rules: "when this happens, do that"
One small rule engine with a few events and actions instead of separate features.
- **Events:** button press, time of day, value above or below a limit, device silent, sensor opened or wet
- **Actions:** lamp or plug, beeper, LED, night light, notification, Wake-on-LAN
- **Examples:** button switches the lamps without the cloud, scenes, doorbell, kitchen timer, colour temperature following the time of day, random lights during a holiday, a small alarm with the siren
- **Open problem:** the tokens of Wi-Fi devices are encrypted until login, so rules for lamps would not work after a restart until then.
- The stock programs also set the LED, so a status colour may disappear.

## 3. Output
### Read API
`GET /api/v1/events?since=N`, for scripts on the home network, described in `docs/API.md`.

### Push
The gateway sends a package with HTTP POST every few minutes to an address the user gives. No open port is needed. Draft of the format, with made-up values:
```json
{"v":1, "gw":"home", "events":[
  {"seq":1234, "t":1798900000, "dev":"s1", "name":"Living room", "type":"temperature", "value":21.4, "unit":"C"},
  {"seq":1235, "t":1798900042, "dev":"b1", "name":"Button 1", "type":"button", "value":"single"},
  {"seq":1236, "t":1798900100, "dev":"b1", "name":"Button 1", "type":"battery", "value":87, "unit":"%"}
]}
```
- `seq` lets the gateway continue where it stopped if the server was not available.
- Off by default, and the user chooses what is sent. Short names of our own (`s1`) instead of the Xiaomi `did`; never a token or key.
- Every gateway has its own key, which can only send, not read.
- One way only: the server cannot send commands, so a broken-into website cannot control the home.
- The server can tell when a gateway goes silent: no power or no internet at home.

### Notifications
Telegram, ntfy or similar: water, freezer, low battery, unknown device on the network.

**To check first for push and notifications:** whether the gateway's `curl` can do HTTPS with certificate checking.

## More devices
- Zigbee sensors for doors, motion and water leaks; the firmware knows about 340 `lumi.*` types.
- Power consumption of plugs that measure it.
- Tuya devices on the local network; each needs its own key, which is hard to get.

## Smaller ideas
- Read-only page with large numbers for a wall tablet
- Outdoor weather next to the indoor values (sends the approximate location to a weather service)
- Warning about a new device on the network; "is it alive" check for a printer, NAS or router
- Presence by phone: unreliable while the phone sleeps, and sensitive data
- Update from the page, with md5 check
- Interface in Hungarian and English
