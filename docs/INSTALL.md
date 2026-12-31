# Installing on the gateway

The commands use `gwinfo`. They were checked against the gateway's own BusyBox in an emulator, and `gwinfo` has run on a real gateway. Automatic start has not been confirmed there yet.

## Where things go
Only `/data` survives a reboot. The root file system is read-only, and `/tmp` is in memory.

| Path | Content |
|---|---|
| `/data/bin/gwinfo` | the program; `/data/bin` is the modified firmware's own folder for extra programs and is already in the telnet `PATH` |
| `/data/worgen-migatewaytools/gwinfo.pass` | the encryption key, locked with your password; the password itself is not in it |
| `/data/worgen-migatewaytools/gwinfo.devices` | names and tokens of your devices, encrypted; `.bak1` to `.bak5` are the backups, `.bak1` is the newest |
| `/data/worgen-migatewaytools/gwinfo.layout` | written by the program when you change the dashboard; delete it to get the original layout back |
| `/data/run.sh` | started by the firmware at the end of every boot, if it is executable |

All settings of these tools live in `/data/worgen-migatewaytools/`. Only the programs (`/data/bin`) and `run.sh` are elsewhere, because the firmware expects them there.

Do not use `/data/scripts/startup.sh`: it **replaces** the stock startup. Keep out of the stock programs' folders as well (`/data/miio`, `/data/zigbee`, `/data/conf` and so on).

## 1. Get the program
Download the test build, [gwinfo/test-binaries/gwinfo](../gwinfo/test-binaries/gwinfo), to your computer. Its md5 is in `gwinfo.md5` next to it.

Or build it on a Linux computer (tools needed: see [gwinfo/CLAUDE.md](../gwinfo/CLAUDE.md)):
```sh
cd gwinfo
./test.sh
md5sum gwinfo
```
Note the md5. The program you built is `gwinfo/gwinfo`.

## 2. Copy it to the gateway
On your computer, put the program alone into an empty folder, because everything in that folder will be visible on your network. Start a temporary web server there:
```sh
python -m http.server 8000
```
Log in to the gateway with telnet (user `admin`, no password). The greeting shows the token and the key, so do not share that part. Replace `PC_IP` with your computer's address:
```sh
mkdir -p /data/bin
wget -O /data/bin/gwinfo.new http://PC_IP:8000/gwinfo
md5sum /data/bin/gwinfo.new
```
If the md5 matches:
```sh
chmod +x /data/bin/gwinfo.new
mv /data/bin/gwinfo.new /data/bin/gwinfo
```
Stop the web server on the computer with Ctrl+C.

## 3. Start it
`/data/bin/gwinfo --version` prints the version. The page shows it at the top as well.
```sh
nohup /data/bin/gwinfo > /dev/null 2>&1 &
```
Started this way it runs until the next reboot. Use it like this for a few days before going on: if something is wrong, a reboot gets rid of it.

## 4. Choose a password and upload your devices
1. Open `http://GATEWAY_IP:8090`. Use the IP address: the page refuses host names.
2. **Choose a password right away**, at least 10 characters and not one you use elsewhere. Until then, whoever opens the page first can choose it.
3. Optional, for lamps and plugs: on the **Settings** page upload the text file saved by [Xiaomi Cloud Tokens Extractor](https://github.com/PiotrMachowski/Xiaomi-cloud-tokens-extractor). You see what changes before anything is saved. Keep that file in a safe place, or delete it: it holds your tokens in plain text.

Supported so far: `yeelink.light.color5`, `yeelink.light.ceiling22`, `cuco.plug.v2eur`. Buttons and thermometers take their names from the list. The IP address may be out of date, the program finds the device by its ID. The file is text like this, one block per device:
```
NAME: Bedroom lamp
ID: 123456789
IP: 192.168.1.50
TOKEN: 32 hexadecimal digits
MODEL: yeelink.light.color5
```
A device that is already in the list is updated, a new one is added, the others stay.

### What the encryption is good for
The device list and its backups can only be read with your password, so a copied file or a stolen backup is useless. It does not protect against someone who is on your home network while the program is running: telnet needs no password there, and the page uses plain HTTP.

### Forgotten password
Write a new one into the file, at least 8 characters, then log in with it. It is encrypted at once:
```sh
echo 'NEW_PASSWORD' > /data/worgen-migatewaytools/gwinfo.pass
```
The device list survives only if somebody has logged in since `gwinfo` was started and has not logged out. Otherwise upload it again; the old backups cannot be opened any more.

## 5. Start it at every boot
This keeps an existing `run.sh` and does not add the line twice:
```sh
[ -f /data/run.sh ] || echo '#!/bin/sh' > /data/run.sh
grep -q /data/bin/gwinfo /data/run.sh || echo '/data/bin/gwinfo > /dev/null 2>&1 &' >> /data/run.sh
chmod +x /data/run.sh
cat /data/run.sh
```
Check the output:
- the first line is `#!/bin/sh`;
- the `gwinfo` line stands on its own and ends with `&`;
- no `exit` comes before it, and no program that keeps running without a `&`.

`run.sh` needs the full path, because `/data/bin` is only in the `PATH` of telnet sessions. Nothing restarts the program if it stops; the stock `app_monitor.sh` only watches the stock programs.

## Updating
**From 0.2.1 or earlier to 0.3.0:** the password and the device list are encrypted at the first start; the password stays the same. Earlier versions cannot read them afterwards. To go back, delete `gwinfo.pass` and `gwinfo.devices*` and write them again, so keep your token list.

Versions before 2026-12-31 kept the password in `/data/gwinfo.pass`. Move it once, otherwise nobody can log in:
```sh
mkdir -p /data/worgen-migatewaytools
chmod 700 /data/worgen-migatewaytools
mv /data/gwinfo.pass /data/worgen-migatewaytools/
```
Repeat step 2, then restart the program:
```sh
killall gwinfo
nohup /data/bin/gwinfo > /dev/null 2>&1 &
```
The password, the devices and the automatic start stay as they are.

## Removing
```sh
killall gwinfo
sed -i '/\/data\/bin\/gwinfo/d' /data/run.sh
rm /data/bin/gwinfo
rm -r /data/worgen-migatewaytools
```

## What survives what
| Event | Installed files |
|---|---|
| Reboot, power cut | kept |
| Firmware update | expected to be kept, because `/data` is a separate partition; stock firmware does not run `/data/run.sh` |
| Factory reset (**10 quick presses of the button**) | **deleted**: program, password and `run.sh` |
| Damaged `/data` file system | the boot script may reformat it, everything is lost |

## Troubleshooting
| Symptom | What to check |
|---|---|
| The page does not open | is it running: `ps` and look for `gwinfo`; start it without `nohup` and the redirection to see the error |
| `bind: Address already in use` | it is already running, or another program uses the port; another port: `gwinfo -p 8091` |
| "Open this page by its IP address" | use the IP address instead of a host name |
| "No usable password" | the file is missing or the password is shorter than 8 characters; fix it and restart the program |
| It asks for the password again | normal after the program or the gateway restarts |
| It does not start after a reboot | `ls -l /data/run.sh` must show `x`; check the points in step 5 |
