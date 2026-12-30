#!/bin/bash
# Kell hozzá: gcc, curl, mosquitto, python3 + cryptography. MIPS-próbához: qemu-user-static, és MIPS=1 ./test.sh
# Minden átmeneti fájl a projekt .tmp/test mappájába kerül. Az út szándékosan relatív: a program rövid útvonalakra számít.
cd "$(dirname "$0")" && sh build.sh || exit 1
T=../.tmp/test; mkdir -p $T; R=$T/fakegw; P=18100
python3 ../tests/fake_gateway.py $R 15433 >$T/fakegw.log 2>&1 & A=$!
mosquitto -p 18885 >/dev/null 2>&1 & B=$!
sleep 1
if [ -n "$MIPS" ]; then BIN="$(command -v qemu-mipsel-static || command -v qemu-mipsel) -cpu 24Kc ./gwinfo"; else gcc -g -fsanitize=address,undefined -w -o $T/gwinfo-native gwinfo.c || exit 1; BIN=$T/gwinfo-native; fi
$BIN -p $P -r $R -i lo -m 15433 -q 18885 2>$T/gwinfo.log & C=$!
trap 'kill $A $B $C 2>/dev/null' EXIT
sleep 2
kill -0 $A && kill -0 $B && kill -0 $C || { echo "HIBA: nem indult el minden, lásd $T/*.log"; exit 1; }
mosquitto_pub -p 18885 -t zigbee/send -m '{"cmd":"report","did":"lumi.a1","params":[{"res_name":"13.1.85","value":1}]}'; sleep .5
bad=0; U=http://127.0.0.1:$P
for p in sys wifi procs zb ble ctl hw methods "ask?v=0" "ask?v=1" "probe?v=3" sniff lan "live?v=0"; do
  curl -s -m 15 "$U/a/$p" | python3 -c "
import sys,json;s=sys.stdin.read();json.loads(s);assert 'SECRET' not in s,'TITOK SZIVÁROG'" 2>$T/e && echo "ok   $p" || { echo "HIBA $p: $(tail -1 $T/e)"; bad=1; }
done
curl -s "$U/a/live?v=0" | grep -q '13.1.85=1' && echo "ok   gombnyomás" || { echo "HIBA gombnyomás"; bad=1; }
[ "$(curl -s -o /dev/null -w '%{http_code}' -X POST "$U/do/led?v=1")" = 403 ] && echo "ok   fejléc nélkül tilt" || bad=1
[ "$(curl -s -o /dev/null -w '%{http_code}' -H 'Content-Type: text/plain' --data-binary $'a=\r\nX-Gw: 1\r\n' "$U/do/led?v=1")" = 403 ] && echo "ok   törzsbe írt fejléc nem számít" || { echo "HIBA törzsbe írt fejléc átment"; bad=1; }
curl -s "$U/a/ask?v=0" | python3 -c "
import sys,json;r=json.loads(json.loads(sys.stdin.read())['r'])['result'];n=json.loads(r['n'])
assert r['vege']==n['vege']=='LATSZIK' and len(r['keys'])==2" 2>$T/e && echo "ok   kitakarás csak a titkokra" || { echo "HIBA kitakarás: $(tail -1 $T/e)"; bad=1; }
for h in "127.0.0.1:$P 200" "localhost 200" "localhost:$P 200" "localhost.pelda.hu 403" "localhostx:$P 403" "pelda.hu 403"; do
  [ "$(curl -s -o /dev/null -w '%{http_code}' -H "Host: ${h% *}" "$U/a/methods")" = "${h#* }" ] && echo "ok   cím: ${h% *}" || { echo "HIBA cím: ${h% *}"; bad=1; }
done
curl -s -X POST -H 'X-Gw: 1' "$U/do/led?v=5" >/dev/null; [ "$(cat $R/sys/class/gpio/gpio{57,56,54}/value | tr -d '\n')" = 101 ] || [ "$(head -qc1 $R/sys/class/gpio/gpio{57,56,54}/value)" = 101 ] && echo "ok   LED" || { echo "HIBA LED"; bad=1; }
[ -s $T/gwinfo.log ] && { cat $T/gwinfo.log; bad=1; }
[ $bad = 0 ] && echo "MINDEN RENDBEN" || exit 1
