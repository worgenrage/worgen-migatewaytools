#!/bin/bash
# Kell hozzá: gcc, curl, mosquitto, python3 + cryptography. MIPS-próbához: qemu-user-static, és MIPS=1 ./test.sh
# Minden átmeneti fájl a projekt .tmp/test mappájába kerül. Az út szándékosan relatív: a program rövid útvonalakra számít.
cd "$(dirname "$0")" || exit 1; [ -n "$NOBUILD" ] || sh build.sh || exit 1
# külön mappa és portok, hogy a natív és a MIPS-próba egyszerre futhasson (NOBUILD=1, egy build.sh után)
T=../.tmp/test$MIPS; mkdir -p $T; R=$T/fakegw; P=1810${MIPS:-0}; MI=1543${MIPS:-3}; MQ=1888${MIPS:-5}
python3 ../tests/fake_gateway.py $R $MI >$T/fakegw.log 2>&1 & A=$!
mosquitto -p $MQ >/dev/null 2>&1 & B=$!
sleep 1
if [ -n "$MIPS" ]; then BIN="$(command -v qemu-mipsel-static || command -v qemu-mipsel) -cpu 24Kc ./gwinfo"; else gcc -g -fsanitize=address,undefined -w -o $T/gwinfo-native gwinfo.c || exit 1; BIN=$T/gwinfo-native; fi
$BIN -p $P -r $R -i lo -m $MI -q $MQ 2>$T/gwinfo.log & C=$!
trap 'kill $A $B $C 2>/dev/null' EXIT
sleep 2
kill -0 $A && kill -0 $B && kill -0 $C || { echo "HIBA: nem indult el minden, lásd $T/*.log"; exit 1; }
U=http://127.0.0.1:$P; bad=0
ck() { [ "$2" = "$3" ] && echo "ok   $1" || { echo "HIBA $1: $2"; bad=1; }; } # név, kapott, várt
st() { command curl -s -o /dev/null -w '%{http_code}' "$@"; }
li() { command curl -s -D $T/fej -X POST -H 'X-Gw: 1' -H "X-Pw: $1" "$U/do/login" | grep -o '"ok":[01]'; }
ck "belépés nélkül tilt (olvasás)" "$(st "$U/a/sys")" 401
ck "belépés nélkül tilt (vezérlés)" "$(st -X POST -H 'X-Gw: 1' "$U/do/led?v=1")" 401
ck "hamis süti nem jó" "$(st -H 'Cookie: gw=' "$U/a/sys")$(st -H 'Cookie: gw=00000000000000000000000000000000' "$U/a/sys")" 401401
ck "hibás jelszó" "$(li rossz)$(grep -ci set-cookie $T/fej)" '"ok":00'
ck "próbálgatás lassítva" "$(li 'teszt%20jelsz%C3%B3%3A%201%25')" '"ok":0'
sleep 2.2
ck "jó jelszó" "$(li 'teszt%20jelsz%C3%B3%3A%201%25')" '"ok":1'
K=$(sed -n 's/^Set-Cookie: gw=\([0-9a-f]*\);.*/\1/p' $T/fej)
curl() { command curl -H "Cookie: gw=$K" "$@"; }
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"report","did":"lumi.a1","params":[{"res_name":"13.1.85","value":1}]}'; sleep .5
for p in sys wifi procs zb ble ctl hw methods "ask?v=0" "ask?v=1" "probe?v=3" sniff lan "live?v=0"; do
  curl -s -m 15 "$U/a/$p" | python3 -c "
import sys,json;s=sys.stdin.read();json.loads(s);assert 'SECRET' not in s,'TITOK SZIVÁROG'" 2>$T/e && echo "ok   $p" || { echo "HIBA $p: $(tail -1 $T/e)"; bad=1; }
done
curl -s "$U/a/live?v=0" | grep -q '13.1.85=1' && echo "ok   gombnyomás" || { echo "HIBA gombnyomás"; bad=1; }
[ "$(curl -s -o /dev/null -w '%{http_code}' -X POST "$U/do/led?v=1")" = 403 ] && echo "ok   fejléc nélkül tilt" || bad=1
[ "$(curl -s -o /dev/null -w '%{http_code}' -H 'Content-Type: text/plain' --data-binary $'a=\r\nX-Gw: 1\r\n' "$U/do/led?v=1")" = 403 ] && echo "ok   törzsbe írt fejléc nem számít" || { echo "HIBA törzsbe írt fejléc átment"; bad=1; }
curl -s "$U/a/ask?v=0" | python3 -c "
import sys,json;r=json.loads(json.loads(sys.stdin.read())['r'])['result'];n=json.loads(r['n'])
assert r['vege']==n['vege']=='LATSZIK' and len(r['keys'])==2
assert set(r['x1'])==set(r['x2'])=={'*'} and r['mac'][0]=='A' and r['cim'][0]=='0'" 2>$T/e && echo "ok   kitakarás csak a titkokra" || { echo "HIBA kitakarás: $(tail -1 $T/e)"; bad=1; }
curl -s "$U/a/ask?v=0&t=1" | python3 -c "
import sys,json;d=json.load(sys.stdin);assert 'SECRET' in d['t'] and '00112233' in d['t'] and 'SECRET' not in d['r'] and '00112233' not in d['r']" 2>$T/e && echo "ok   titkok mutatása kérésre" || { echo "HIBA titkok mutatása: $(tail -1 $T/e)"; bad=1; }
curl -s "$U/a/sniff" >/dev/null; sleep .5
mosquitto_pub -p $MQ -t proba/x -m '{"a":"00112233445566778899aabbccddeeff","mac":"AA:BB","token":"SECRET"}'; sleep .5
curl -s "$U/a/sniff?t=1" | python3 -c "
import sys,json;d=json.load(sys.stdin);m,t=str(d['m']),str(d['t']);assert 'AA:BB' in m and 'SECRET' not in m and '0011' not in m and 'SECRET' in t and '0011' in t" 2>$T/e && echo "ok   MQTT-kitakarás" || { echo "HIBA MQTT-kitakarás: $(tail -1 $T/e)"; bad=1; }
for h in "127.0.0.1:$P 200" "localhost 200" "localhost:$P 200" "localhost.pelda.hu 403" "localhostx:$P 403" "pelda.hu 403"; do
  [ "$(curl -s -o /dev/null -w '%{http_code}' -H "Host: ${h% *}" "$U/a/methods")" = "${h#* }" ] && echo "ok   cím: ${h% *}" || { echo "HIBA cím: ${h% *}"; bad=1; }
done
curl -s -X POST -H 'X-Gw: 1' "$U/do/led?v=5" >/dev/null; [ "$(cat $R/sys/class/gpio/gpio{57,56,54}/value | tr -d '\n')" = 101 ] || [ "$(head -qc1 $R/sys/class/gpio/gpio{57,56,54}/value)" = 101 ] && echo "ok   LED" || { echo "HIBA LED"; bad=1; }
curl -s -X POST -H 'X-Gw: 1' "$U/do/logout" >/dev/null; ck "kijelentkezés után tilt" "$(st -H "Cookie: gw=$K" "$U/a/sys")" 401
kill $C; wait $C 2>/dev/null; rm $R/data/gwinfo.pass; $BIN -p $P -r $R -i lo -m $MI -q $MQ 2>>$T/gwinfo.log & C=$!; sleep 1.5
ck "jelszófájl nélkül nincs belépés" "$(li '')$(st "$U/a/sys")" '"ok":0401'
[ -s $T/gwinfo.log ] && { cat $T/gwinfo.log; bad=1; }
[ $bad = 0 ] && echo "MINDEN RENDBEN" || exit 1
