# gwinfo

Takarékos weboldal a gatewayre, alapból a 8090-es porton. A közös tudnivalók és tiltások a fő `CLAUDE.md`-ben vannak.

**Állapot:** utánzott gatewayen és MIPS-emulátorban hibátlan, **a valódi eszközön még nem futott**.

## Fájlok
- `gwinfo.c`: a teljes program, egy szál, egy folyamat, `poll()`
- `index.html`: a felület, fordításkor gzipelve kerül a binárisba (`page.h`, generált)
- `names.h`: típusnevek (Zigbee-modell vagy Bluetooth-pid → név)
- `build.sh`: MIPS-fordítás, `test.sh`: teszt az utánzott gatewayjel

## Fordítás és teszt
```sh
pip install ziglang cryptography          # szükség esetén venv-ben
sudo apt install gcc curl mosquitto mosquitto-clients qemu-user-static
./test.sh          # natív, memóriaellenőrzéssel
MIPS=1 ./test.sh   # a kiadandó bináris emulátorban
# egyszerre is futhatnak: sh build.sh, majd mindkettő NOBUILD=1-gyel
```
Kiadás előtt mindkettőnek hibátlannak kell lennie. Minden átmeneti fájl a projekt `.tmp/` mappájába kerül.

## Elvek, ezeket ne rontsd el
- A flashre nem ír.
- **Jelszó:** induláskor a `/data/gwinfo.pass` első sorából jön (8–126 bájt), kódba és repóba soha nem kerül. Ha nincs ilyen fájl, senki sem léphet be. Belépés nélkül csak a kezdőlap és a `/do/login` érhető el.
- A munkamenet kulcsa csak a memóriában él, újraindítás után újra be kell lépni. Hibás jelszó után 2 mp várakozás.
- Kitakarás: mezőnév (`mask()`) és kinézet (`shape()`: hosszú hexa vagy base64) alapján. A `t=1` az eredetit is visszaadja, de a letöltött jelentésbe csak a kitakart változat kerülhet.
- Ha senki nem nézi az oldalt, nem dolgozik. Az MQTT `#` figyelés 15 mp után magától leáll.
- Módosítás csak `POST` és `X-Gw: 1` fejléc mellett. Az oldal csak IP-címen szólítható meg.
- A miIO-n csak a `Q[]` lista lekérdezései és az `act()` műveletei mehetnek ki, szabadon beírt parancs nem.
- Minden külső szöveg `J()`-n megy át, a miIO- és MQTT-tartalom `redact()`-on is (listák, objektumok és szövegbe ágyazott JSON is).
- `run()` csak rögzített parancsot futtat, felhasználói bemenet nem kerülhet bele.
- Sziréna: legfeljebb 1 mp egy kattintásra. A riasztó mód váltása és az újraindítás rákérdez.

## API
| Út | Tartalom |
|---|---|
| `GET /a/sys`, `/a/wifi`, `/a/procs` | rendszer, Wi-Fi, folyamatok |
| `GET /a/zb`, `/a/ble` | Zigbee-, illetve Bluetooth- és Mesh-eszközök |
| `GET /a/live?v=N` | Zigbee-események az N. után |
| `GET /a/ctl` | riasztó és jelzőfény állapota |
| `GET /a/methods`, `/a/ask?v=I` | lekérdezések listája, egy kipróbálása |
| `GET /a/probe?v=SIID` | egy szolgáltatás 30 tulajdonsága |
| `GET /a/hw`, `/a/sniff`, `/a/lan`, `/a/aps` | hardverleltár, MQTT élőben, hálózat, Wi-Fi-k |
| `/a/ask`, `/a/sniff` + `t=1` | a kitakart mellett az eredeti szöveg is (`t` mező) |
| `POST /do/login` (`X-Pw` fejléc), `/do/logout` | belépés, kilépés minden böngészőből |
| `POST /do/led?v=0..7` | bitek: 1 piros, 2 zöld, 4 kék |
| `POST /do/beep?v=0..3`, `/do/arm?v=0..3`, `/do/night?v=0,1`, `/do/reboot?v=1` | csipogó, riasztó mód, jelzőfény, újraindítás |

Kapcsolók: `-p` webport, `-r` gyökérmappa teszthez, `-i` interfész, `-m` miIO-port, `-q` MQTT-port.

## Következő lépés
A felhasználó felteszi, lefuttatja a Felderítés fület, és elmondja az eredményt. Ez alapján frissítsd a `docs/FELDERITES.md` „Nyitott kérdések” részét.

## Ismert apróság
A „Nincs MQTT-kapcsolat” üzenet a kapcsolat visszatérése után is kint marad, amíg fület nem váltasz.
