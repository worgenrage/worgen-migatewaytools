# worgen-migatewaytools

Eszközök egy modolt Xiaomi mgl03 gatewayhez. Minden modul külön mappa, saját `CLAUDE.md`-vel. Ez a fájl a közös tudás, minden modulra érvényes.

- `gwinfo/`: weboldal (vezérlés, állapot, felderítés)
- `docs/FELDERITES.md`: részletes felderítés. **Olvasd el, mielőtt az eszközről állítasz valamit**, és ide írd az új eredményeket.
- `tests/fake_gateway.py`: utánzott gateway, minden modulhoz

## Munkamódszer
- A felhasználó magyarul beszél, közvetlen stílusban. **Csak azt építsd meg, amit kér.** Ha kérdez, válaszolj, ne fejlessz.
- Ez a szerver **nem éri el a gatewayt**. A kész programot a felhasználó tölti le és próbálja ki. Ne mondd valamire, hogy működik az eszközön, amíg ő vissza nem igazolta.
- **Először a firmware-be nézz bele, csak utána a netre.** A tapasztalat szerint ott van a válasz.
- Egyszerre kevés, bemásolható parancsot adj, és előbb gondold végig, létezik-e a gateway shelljében (lásd a buktatókat).
- Közös kódnak (`common/`) csak akkor csinálj mappát, ha már két modul használja.

## Az eszköz röviden
`lumi.gateway.mgl03`, firmware 1.5.6_0001, 20231031-es zvldz-mod. RTL8197F, MIPS 24Kc (mips32r2, little-endian, **FPU nélkül**), Linux 3.10.90, uClibc 0.9.33, 64 MB RAM, `/data` írható (kb. 42 MB szabad), a gyökér írásvédett.

**Fordítási cél:** `mipsel-linux-musleabi`, `-mcpu=mips32r2+soft_float`, statikusan. Go-nál: `GOARCH=mipsle GOMIPS=softfloat`. C-ben kb. 170 kB, Go-ban kb. 7,5 MB lett ugyanaz a feladat, ezért **C az alap**.

## Buktatók
**Shell (BusyBox 1.22.1)**
- `grep`: nincs `-E`, csak alap reguláris kifejezés. `df`: nincs `-h`, a sima `df` kB-ot ír.
- Nincs `mosquitto_sub` és `mosquitto_pub`, csak a szerver (`mosquitto`).
- Van `curl`, `nano`, `htop`, `socat`, `tcpdump`, `strace`, `openssl`. A `wget`-re csak sima HTTP-nél számíts, HTTPS-hez `curl -k`, utána `md5sum`.
- Bináris fájlon (`*.db`) a `grep` kiöntheti a nyers tartalmat, kulcsokkal együtt. Ne kérj ilyet.
- `set_led.sh` kész parancs, de a `get_arming_state`, `start_alarm`, `get_all_rules` és társaik **belső üzenetnevek, nem shell-parancsok**.

**Adatok**
- A `mible_local.db` számkódot (pid) tárol, típusnevet nem; a mezők szóköz nélkül követik egymást. SQLite-ként kell olvasni.
- A Bluetooth-események `openmiio_agent` nélkül nem jelennek meg az MQTT-n, a Zigbee-események (`zigbee/send`) igen.
- A gateway BTHome-adást várhatóan nem ért, csak a Xiaomi saját formátumát.
- Két MQTT-kliens azonos azonosítóval folyamatosan kidobja egymást. Modulonként más azonosító kell.
- A telnetes belépés kiírja a tokent és a kulcsot. Kérd meg a felhasználót, hogy azt a részt hagyja ki.

**Rendszer**
- 3.10-es kernel: nincs `MemAvailable` a `/proc/meminfo`-ban.
- `/opt` nincs, ezért az Entware nem telepíthető simán.
- Wi-Fi-s eszközök nem a gatewayen mennek át. Azokat csak a hálózaton lehet megtalálni.
- A LED-et a gyári program is állítja, a beállított szín eltűnhet.

## ⛔ Soha ne futtasd, és ne kérd a felhasználótól
`flash`, `fw_update`, `run_ble_dfu.sh`, `boot_ble_dfu.sh`, `factory_test`, `factory_reset.sh`, `network_reset.sh`, `miio_restore.sh`, `recover_hk.sh`, `reinit.sh`, `scan_ble.sh`, bármi `reset_*` vagy `wifi_*`, `zigbee_reset.sh`, `ubiformat`, `ubimkvol`, `nandwrite`, `boot_ctrl` írásra. Leválaszthatják a hálózatról, vagy használhatatlanná tehetik az eszközt. Firmware-t a Mi Home-ból se frissítsen.

## Titkok
Token, `key`, `did`, `device.conf`, beaconkey, `mible_local.db`, a felhasználó IP- és MAC-címei, a letöltött Felderítés-jelentés: **egyik sem kerülhet a repóba**, naplóba vagy commit-üzenetbe. GitHub-token nem kerülhet a gatewayre. Port-továbbítást ne javasolj: jelszó nélküli telnet és MQTT van rajta.

## Eljuttatás a gatewayre
Kiadáskor add meg az md5-öt. Privát repóból a gateway nem tud letölteni; ilyenkor a felhasználó gépéről megy át (`python -m http.server 8000`, majd `wget http://GÉP_IP:8000/FÁJL`). Nyilvános kiadásból:
```sh
killall MODUL; cd /data && curl -k -L -o MODUL URL && md5sum MODUL && chmod +x MODUL
./MODUL > /dev/null 2>&1 &
```
Automatikus indítás (`/data/run.sh`) csak azután, hogy pár napig stabilan futott, és a felhasználó kérte.
