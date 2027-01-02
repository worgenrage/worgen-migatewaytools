# Installing on the gateway

The commands use `gwinfo`. They were checked against the gateway's own BusyBox in an emulator, and `gwinfo` has run on a real gateway. Running as a service (`-d`) works there too; automatic start at boot has not been tried on a real gateway yet.

## Where things go
You copy **one file**, `/data/bin/gwinfo`. Only the folder `/data/bin` has to be created for it, the command in step 2 does that. The program creates `/data/worgen-migatewaytools/` and everything in it when it needs them.

Only `/data` survives a reboot. The root file system is read-only, and `/tmp` is in memory.

| Path | Content |
|---|---|
| `/data/bin/gwinfo` | the program; `/data/bin` is the modified firmware's own folder for extra programs and is already in the telnet `PATH` |
| `/data/worgen-migatewaytools/gwinfo.pass` | the encryption key, locked with your password; the password itself is not in it |
| `/data/worgen-migatewaytools/gwinfo.devices` | names and tokens of your devices, encrypted; `.bak1` to `.bak5` are the backups, `.bak1` is the newest |
| `/data/worgen-migatewaytools/gwinfo.layout` | written by the program when you change the dashboard; delete it to get the original layout back |
| `/data/worgen-migatewaytools/gwinfo.log` | what the program did and why it stopped, at most 64 kB; the one before it is `gwinfo.log.1` |
| `/data/worgen-migatewaytools/history/` | readings and events, at most 5 MB unless you change it in Settings; not encrypted. `devices` lists the IDs of the devices |
| `/data/worgen-migatewaytools/gwinfo.history` | what is kept in the history and how much; written when you change it |
| `/data/run.sh` | started by the firmware at the end of every boot, if it is executable |

All settings live in `/data/worgen-migatewaytools/`. Only the program (`/data/bin`) and `run.sh` are elsewhere, because the firmware expects them there.

Do not use `/data/scripts/startup.sh`: it **replaces** the stock startup. Keep out of the stock programs' folders as well (`/data/miio`, `/data/zigbee`, `/data/conf` and so on).

## 1. Look up the md5
Open the [latest release](https://github.com/worgenrage/worgen-migatewaytools/releases/latest) in a browser. Its description states the md5 of the program; the file `gwinfo.md5` there holds the same.

You can also build the program on a Linux computer (tools needed: see [gwinfo/CLAUDE.md](../gwinfo/CLAUDE.md)). It becomes `gwinfo/gwinfo`, and has to be copied with way B below:
```sh
cd gwinfo
./test.sh
md5sum gwinfo
```

## 2. Copy it to the gateway
Log in to the gateway with telnet (user `admin`, no password). The greeting shows the token and the key, so do not share that part.

**A: the gateway downloads it from GitHub**
```sh
mkdir -p /data/bin
U=https://github.com/worgenrage
U=$U/worgen-migatewaytools
U=$U/releases/latest/download
curl -k -L -o /data/bin/gwinfo.new $U/gwinfo
md5sum /data/bin/gwinfo.new
```
The address is put together from short lines so that they can be copied easily; enter all of them in the same telnet session.

`-k` is there because the gateway may not be able to check GitHub's certificate. That is why you must compare the md5 with the one you see in the browser.

**B: through your computer**, if the gateway has no internet access or you built the program. Put `gwinfo` alone into an empty folder on the computer, because everything in that folder will be visible on your network, and start a temporary web server there. Stop it with Ctrl+C when you are done:
```sh
python -m http.server 8000
```
On the gateway, with your computer's address in place of `PC_IP`:
```sh
mkdir -p /data/bin
wget -O /data/bin/gwinfo.new http://PC_IP:8000/gwinfo
md5sum /data/bin/gwinfo.new
```

**Then, only if the md5 matches:**
```sh
chmod +x /data/bin/gwinfo.new
mv /data/bin/gwinfo.new /data/bin/gwinfo
```

## 3. Start it
`/data/bin/gwinfo --version` prints the version. The page shows it at the top as well.
```sh
/data/bin/gwinfo -d
```
It answers with one line and goes on in the background as a service, also after you close telnet. If it crashes or hangs, it is started again; after that you have to log in again, because the password is stored nowhere. It runs until the next reboot. Use it like this for a few days before going on to step 5: if something is wrong, a reboot gets rid of it.

| Command | What it does |
|---|---|
| `gwinfo --status` | is it running, since when, and the last lines of the log |
| `gwinfo --stop` | stops it |
| `gwinfo --restart` | stops it and starts it as a service; options such as `-p 8091` have to be given again |
| `gwinfo` | runs in the terminal and writes its messages there; Ctrl+C stops it |

The log is on the System page too. Its times are in UTC; `up` is how long the gateway had been running, because its clock may be wrong right after a boot.

## 4. Choose a password and upload your devices
1. Open `http://GATEWAY_IP:8090`. Use the IP address: the page refuses host names.
2. **Choose a password right away**, at least 10 characters and not one you use elsewhere. Until then, whoever opens the page first can choose it.
3. Optional, for lamps and plugs: on the **Settings** page upload a text file with the list shown by [Xiaomi Cloud Tokens Extractor](https://github.com/PiotrMachowski/Xiaomi-cloud-tokens-extractor); [how to make it](../README.md#getting-the-tokens). You see what changes before anything is saved. Keep that file in a safe place, or delete it: it holds your tokens in plain text.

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
Do this only after it has run well for a few days. On its own, `run.sh` looks like [gwinfo/run.sh](../gwinfo/run.sh). This keeps an existing `run.sh` and does not add the line twice:
```sh
[ -f /data/run.sh ] || echo '#!/bin/sh' > /data/run.sh
grep -q /data/bin/gwinfo /data/run.sh || echo '/data/bin/gwinfo -d' >> /data/run.sh
chmod +x /data/run.sh
cat /data/run.sh
```
Check the output:
- the first line is `#!/bin/sh`;
- the `gwinfo` line stands on its own;
- no `exit` comes before it, and no program that keeps running without a `&`.

`run.sh` needs the full path, because `/data/bin` is only in the `PATH` of telnet sessions. Wi-Fi and MQTT may come up later than the program, it waits for them.

## Updating
Repeat step 2, then:
```sh
/data/bin/gwinfo --restart
```
The password, the devices and the automatic start stay as they are.

**From 0.3.2 or earlier to 0.4.0 or later:** the old program does not know these commands, so stop it once with `killall gwinfo`, then start the new one with `/data/bin/gwinfo -d`. If `run.sh` already has a `gwinfo` line, change it to `/data/bin/gwinfo -d`.

**From 0.2.1 or earlier to 0.3.0 or later:** the password and the device list are encrypted at the first start; the password stays the same. Earlier versions cannot read them afterwards. To go back, delete `gwinfo.pass` and `gwinfo.devices*` and write them again, so keep your token list.

Builds before 0.1.0 kept the password in `/data/gwinfo.pass`. Move it once, otherwise nobody can log in:
```sh
mkdir -p /data/worgen-migatewaytools
chmod 700 /data/worgen-migatewaytools
mv /data/gwinfo.pass /data/worgen-migatewaytools/
```

## Removing
```sh
/data/bin/gwinfo --stop
[ -f /data/run.sh ] && sed -i '/\/data\/bin\/gwinfo/d' /data/run.sh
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
| The page does not open | `gwinfo --status`; the reason is at the end of the log |
| `port 8090 cannot be used` | an older version is still running (`killall gwinfo`), or another program uses the port; another port: `gwinfo -d -p 8091` |
| "gwinfo.pass is missing, but there is a device list" | put the file back from a copy, or write a new password into it as under "Forgotten password" |
| "Open this page by its IP address" | use the IP address instead of a host name |
| "The password in gwinfo.pass has to be 8 to 126 characters long" | the password written into the file by hand is too short or too long; write another one, no restart is needed |
| "gwinfo.pass is damaged" | put it back from a copy, or see "Forgotten password" |
| It asks for the password again | normal after the program or the gateway restarts; the System page shows whether there was a fault |
| It does not start after a reboot | `ls -l /data/run.sh` must show `x`; check the points in step 5 |
