# Felderítés: lumi.gateway.mgl03

Jelölés: ✅ a felhasználó eszközén látott · 📦 az 1.5.6_0001 mod kibontott firmware-éből · 🌐 külső forrásból · ❓ még nem próbált

## Hardver
| Rész | Adat | Forrás |
|---|---|---|
| Processzor és Wi-Fi | Realtek RTL8197F(S), MIPS 24Kc V8.5, 660 BogoMIPS, mips32r2, 2,4 GHz | ✅ 🌐 |
| RAM | 58384 kB látható (64 MB), kb. 8,7 MB teljesen szabad | ✅ |
| Flash | 128 MB NAND | ✅ 🌐 |
| Zigbee | Silicon Labs EFR32MG1B232, `/dev/ttyS2`, 115200 | ✅ 🌐 |
| Bluetooth | Silicon Labs EFR32BG, Xiaomi MHCB03P modul, `/dev/ttyS1` | ✅ 🌐 |
| Egyéb | csipogó (`/dev/buzzer`), RGB LED, gomb (`/dev/input/event0`), microUSB | 📦 🌐 |
| Kivezetések | UART (3,3 V) és Ethernet (4 pont, trafó kell hozzá). Az `eth0`-t az `rcS` lekapcsolja. | 📦 🌐 |

A panel fotója: serrj-sv/lumi.gateway.mgl03, `media/mgl03_back_uart_eth.jpg`

## LED ✅
`set_led.sh R G B` a `/sys/class/gpio/gpioN/value` fájlokba ír, 1 = világít.

| Láb | Szín | Hol a `set_led.sh`-ban |
|---|---|---|
| 57 | piros | 1. |
| 56 | zöld | 2. |
| 54 | kék | 3. |

`0 0 1` kék, `0 1 1` türkiz, `1 1 1` fehér. Fényerő-szabályozás nincs.
További lábak a scriptekben 📦: 31 a Bluetooth-chip, 18 a Zigbee-chip resetje. **Ne nyúlj hozzájuk.**

## Partíciók ✅
| mtd | Név | Méret |
|---|---|---|
| 0–3 | bootloader, boot_info, factory, mtd_oops | 640 kB, majd 128 kB-onként |
| 4 | bbt | 1 MB |
| 5, 6 | linux_1, rootfs_1 | 3 MB, 25 MB |
| 7, 8 | linux_2, rootfs_2 | 3 MB, 25 MB |
| 9 | homekit | 1 MB |
| 10 | AppData, UBIFS a `/data`-n | 56 MB, kb. 42 MB szabad |

## Futó programok ✅
| Program | Feladat |
|---|---|
| `miio_client` | felhő és Mi Home, helyi TCP 54322 és 54323 |
| `miio_agent` | belső üzenetközpont, `/tmp/miio_agent.socket` |
| `basic_gw` | hardver: LED, csipogó, gomb |
| `basic_app` | riasztó mód, gateway-tulajdonságok |
| `Lumi_Z3GatewayHost_MQTT`, `zigbee_agent`, `zigbee_gw` | Zigbee |
| `silabs_ncp_bt` | Bluetooth és Mesh, a legtöbb memória ezé |
| `mijia_automation` | helyben futó Mi Home-szabályok |
| `homekitserver` | Apple HomeKit |
| `central_lite` | kapcsolat egy Xiaomi központi hubbal |
| `mosquitto` | MQTT, 1883, minden interfészen, jelszó nélkül |

Az `app_monitor.sh` figyeli ezeket, és újraindítja a leállókat 📦. Nyitott TCP-portok: 23, 1883, valamint helyben 54322 és 54323.

## Indulás 📦
`/etc/init.d/rcS`: `/data` csatolása, `telnetd`, `mosquitto`, majd `/data/scripts/startup.sh`, ha van, különben a gyári `startup.sh`. A `/data/run.sh` a végén fut le, ha futtatható. **A `/data/scripts/startup.sh` a gyári indítást váltja ki, ezért ne használd.**

## Belső üzenetek
Címek a `miio_agent`-ben 🌐 (openmiio_agent): 1 `basic_gw`, 2 Bluetooth, 4 Zigbee, 8 HomeKit, 16 automatizálás, 32 `basic_app`, 128 central.

- **Csipogó** ❓: `{"id":1,"_to":1,"method":"local.status","params":"start_alarm,MÁSODPERC,1-3"}`, leállítás: `stop_alarm`. Hangminták a firmware-ben 📦: `alarm_long_one`, `alarm_short_one`, `alarm_short_two`.
- **Helyi miIO** ❓: UDP 54321, token a `/data/miio/device.token`-ben (16 nyers bájt), did a `/data/miio/device.conf`-ban.

### Tulajdonságok (siid.piid) 🌐 ❓
| Szám | Jelentés |
|---|---|
| 3.1 | riasztó mód: 0 alap, 1 otthon, 2 távol, 3 alvás |
| 3.9, 3.10, 3.11 | alap mód: késleltetés (0–60 mp), időtartam, hangerő (0–3) |
| 3.12–3.20 | ugyanez az otthon, távol és alvás módhoz |
| 3.21, 3.22 | kért mód (HomeKit), riasztás |
| 4.1 | gomb: 1, 2, 3 nyomás, 10 nyomás, 16 = 5 mp, 21 = 10 mp hosszan |
| 6.6 | éjszakai jelzőfény |
| 7.1 | véletlen törlés elleni védelem |

⚠️ **A gomb 10 gyors megnyomása gyári visszaállítás.**

### Ígéretes üzenetnevek 📦 ❓
Lekérdezők, a `gwinfo` ezeket próbálja végig: `miIO.info`, `miIO.get_all_rules`, `miIO.get_mijia_local_auto_ver`, `miIO.ble_gateway_state`, `miIO.ble_gateway_version`, `get_arming_state`, `get_zigbee_channel`, `get_transmit_power`, `get_device_list` és társaik.
Későbbre: `miIO.local_scene_run` (szabály indítása), a paraméterezése ismeretlen.
Kulcsot adhatnak vissza, **ne kérdezd le**: `_sync.ble_mesh_ctl_appkey_get`, `_sync.ble_mesh_ctl_netkey_get`, `get_device_token`, `get_device_key`, `get_device_pincode`.

## Zigbee
- Csatlakoztatva ✅: 2 db `lumi.sensor_switch` (Xiaomi WXKG01LM nyomógomb)
- Támogatott 📦: kb. 340 `lumi.*` típusnév szerepel a programokban, és 7 IKEA TRÅDFRI izzó (E14, E27, GU10); a leírások: `/etc/zigbee_gw_conf/`
- MQTT, `zigbee/send` 🌐: `{"cmd":"report","did":"…","params":[{"res_name":"13.1.85","value":1}]}`

| res_name | Jelentés |
|---|---|
| 13.1.85 | gomb: 1–4 nyomás, 16 hosszú, 17 felengedve, 128 sok |
| 0.1.85, 0.2.85 | hőmérséklet × 100, páratartalom × 100 |
| 8.0.2008, 8.0.2001 | elem mV-ban, elem %-ban |

- Más márkákhoz egyedi Zigbee-firmware és ZHA vagy Zigbee2MQTT kell, külön gépen. Ilyenkor a Mi Home Zigbee-része kiesik.

## Bluetooth
`/data/miio/mible_local.db` ✅ (110 kB, SQLite). Szerkezet 📦:
- `gateway_authed_table(macpid, mac, pid, token, did, beaconkey)`: a MAC bájtsorrendje fordított
- `mesh_device_v3(did, mac, pdid, …)`, `mesh_pdid_v3(pdid, product_name)`

❓ Nem tudjuk, van-e hozzákötött eszköz. A felhasználónak van két hőmérője:
- **LYWSD02MMC** (nagy, e-ink óra), gyári firmware-rel. Pid: 1115, 5860 vagy 9538. Vezeték nélkül nem írható át, csak programozóval.
- **LYWSD03MMC** (kicsi), pvvx v59 firmware-rel, BTHome-adással. A gateway ezt várhatóan nem érti; `MIJIA` adástípussal és a régi bindkey-jel működhet.

## HomeKit 📦
Átad: lámpa (fényerő, színhőmérséklet), kapcsoló, függöny, mozgás-, nyitás-, víz-, füst- és fényérzékelő, gomb, riasztórendszer.

## Wi-Fi ✅
Kb. 90 percenként megszakad, és 1–2 mp alatt visszatér. A csoportkulcs TKIP, tehát a router vegyes WPA/WPA2 módban van. Javasolt a WPA2 (csak AES). A bontás oka nem ismert.

## Nyitott kérdések
- [ ] Elindul és stabil a `gwinfo` az eszközön? Mennyi memóriát használ?
- [ ] Válaszol a helyi miIO a tokennel?
- [ ] Megszólal a csipogó a gyári `miio_agent`-en át?
- [ ] Van Bluetooth- vagy Mesh-eszköz az adatbázisban?
- [ ] Mely üzenetekre és tulajdonságokra válaszol?
- [ ] Vannak LED-lámpák a hálózaton (Yeelight vagy miIO)?

## 1.5.7_0001 (mod 20251016) az 1.5.6_0001-hez képest 📦
Csak elemzés, a kibontott fájlok és a bennük lévő szövegek alapján (2026-12-30). Az eszközön 1.5.6 fut.

| Rész | Változás |
|---|---|
| Bluetooth-firmware (`.gbl`), `silabs_ncp_bt`, `Lumi_Z3GatewayHost_MQTT`, `mosquitto`, scriptek | bájtra azonos |
| Kernel, `basic_app`, `basic_gw`, `zigbee_gw`, `miio_agent`, `homekitserver` | gyakorlatilag csak újrafordítás (dátum, verzió, útvonal) |
| `mijia_automation` 1.6.1 → 1.6.3 | nyári időszámítás kezelése az időzített szabályoknál, kínai munkanap-naptár javítása |
| `miio_client`, 2021-es → 2024-es kiadás | új alapkönyvtár, több offline-ok naplózása, új Wi-Fi-vezérlő üzenetek |
| `central_lite` 1.1.0 → 1.1.2 | beépített tanúsítvány, újrakapcsolódás |
| `zigbee_agent` | a kód változott, de új funkcióra utaló szöveg nincs benne |

A mod kiegészítései változatlanok. A `gwinfo` összes lekérdezésneve az 1.5.7-ben is megvan.

## A firmware kibontása
```sh
sudo apt install squashfs-tools unzip binutils
git clone --depth 1 https://github.com/zvldz/mgl03_fw fw/src
cd fw && unzip -o src/firmware/custom/mgl03_1.5.6_0001_mod20231031/*.zip
python3 -c "import glob;d=open(glob.glob('root_*.bin')[0],'rb').read();open('root.sqsh','wb').write(d[d.find(b'hsqs'):])"
unsquashfs -no-xattrs -d rootfs root.sqsh
```

## Források
- zvldz/mgl03_fw: firmware-ek és a mod
- AlexxIT/openmiio_agent, AlexxIT/XiaomiGateway3: belső protokollok, eszközlista
- serrj-sv/lumi.gateway.mgl03: UART-visszaállítás, panelfotó
- pvvx/ATC_MiThermometer: hőmérő-firmware
