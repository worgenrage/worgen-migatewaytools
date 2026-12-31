#!/bin/bash
# Needs: gcc, curl, mosquitto, python3 with the cryptography package, and the right to listen to raw packets (CAP_NET_RAW) for the Bluetooth part. For the MIPS run: qemu-user-static, then MIPS=1 ./test.sh
# All temporary files go to the project's .tmp/test folder. The path is relative on purpose: the program expects short paths.
cd "$(dirname "$0")" || exit 1; [ -n "$NOBUILD" ] || sh build.sh || exit 1
# separate folder and ports, so the native and MIPS runs can run at the same time (NOBUILD=1, after one build.sh)
T=../.tmp/test$MIPS; mkdir -p $T; R=$T/fakegw; P=1810${MIPS:-0}; MQ=1888${MIPS:-5}; MI=1543${MIPS:-2}; CP=1544${MIPS:-3}
python3 ../tests/fake_gateway.py $R $MI $CP >$T/fakegw.log 2>&1 & A=$!
mosquitto -p $MQ >/dev/null 2>&1 & B=$!
sleep 1
if [ -n "$MIPS" ]; then BIN="$(command -v qemu-mipsel-static || command -v qemu-mipsel) -cpu 24Kc ./gwinfo"; else gcc -g -fsanitize=address,undefined -w -o $T/gwinfo-native gwinfo.c || exit 1; BIN=$T/gwinfo-native; fi
$BIN -p $P -r $R -i lo -q $MQ -m $MI -c $CP 2>$T/gwinfo.log & C=$!
trap 'kill $A $B $C 2>/dev/null' EXIT
sleep 2
kill -0 $A && kill -0 $B && kill -0 $C || { echo "FAIL: not everything started, see $T/*.log"; exit 1; }
U=http://127.0.0.1:$P; bad=0
ck() { [ "$2" = "$3" ] && echo "ok   $1" || { echo "FAIL $1: $2"; bad=1; }; } # name, got, expected
st() { command curl -s -o /dev/null -w '%{http_code}' "$@"; }
li() { command curl -s -D $T/hdr -X POST -H 'X-Gw: 1' -H "X-Pw: $1" "$U/do/login" | grep -o '"ok":[01]'; }
V=$(sed -n 's/^#define VERSION "\([^"]*\)".*/\1/p' gwinfo.c)
ck "version" "$($BIN --version) $($BIN -v)" "gwinfo $V gwinfo $V"
ck "version is in the changelog" "$(grep -c "^## gwinfo $V " ../CHANGELOG.md)" 1
ck "blocked without login (read)" "$(st "$U/a/sys")" 401
ck "blocked without login (control)" "$(st -X POST -H 'X-Gw: 1' "$U/do/led?v=1")" 401
ck "fake cookie rejected" "$(st -H 'Cookie: gw=' "$U/a/sys")$(st -H 'Cookie: gw=00000000000000000000000000000000' "$U/a/sys")" 401401
ck "wrong password" "$(li wrong)$(grep -ci set-cookie $T/hdr)" '"ok":00'
ck "guessing slowed down" "$(li 't%C3%A9st%20p%C3%A4ssword%3A%201%25')" '"ok":0'
sleep 2.2
ck "correct password" "$(li 't%C3%A9st%20p%C3%A4ssword%3A%201%25')" '"ok":1'
K=$(sed -n 's/^Set-Cookie: gw=\([0-9a-f]*\);.*/\1/p' $T/hdr)
curl() { command curl -H "Cookie: gw=$K" "$@"; }
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"report","did":"lumi.a1","params":[{"res_name":"13.1.85","value":1}]}'; sleep .5
for p in sys wifi procs zb ble ctl hw walk methods link radio devs bt "dev?v=0" "dev?v=1" "log?v=0" "log?v=1" "ask?v=0" "ask?v=1" "probe?v=3" sniff lan "live?v=0"; do
  curl -s -m 15 "$U/a/$p" | python3 -c "
import sys,json;s=sys.stdin.read();json.loads(s);assert 'SECRET' not in s,'SECRET LEAKED'" 2>$T/e && echo "ok   $p" || { echo "FAIL $p: $(tail -1 $T/e)"; bad=1; }
done
curl -s "$U/a/live?v=0" | grep -q '13.1.85=1' && echo "ok   button press" || { echo "FAIL button press"; bad=1; }
[ "$(curl -s -o /dev/null -w '%{http_code}' -X POST "$U/do/led?v=1")" = 403 ] && echo "ok   blocked without the header" || bad=1
[ "$(curl -s -o /dev/null -w '%{http_code}' -H 'Content-Type: text/plain' --data-binary $'a=\r\nX-Gw: 1\r\n' "$U/do/led?v=1")" = 403 ] && echo "ok   header in the body is ignored" || { echo "FAIL header in the body was accepted"; bad=1; }
curl -s "$U/a/ask?v=0" | python3 -c "
import sys,json;r=json.loads(json.loads(sys.stdin.read())['r'])['result'];n=json.loads(r['n'])
assert r['end']==n['end']=='VISIBLE' and len(r['keys'])==2
assert set(r['x1'])==set(r['x2'])=={'*'} and r['mac'][0]=='A' and r['addr'][0]=='0'" 2>$T/e && echo "ok   only secrets are masked" || { echo "FAIL masking: $(tail -1 $T/e)"; bad=1; }
curl -s "$U/a/ask?v=0&t=1" | python3 -c "
import sys,json;d=json.load(sys.stdin);assert 'SECRET' in d['t'] and '00112233' in d['t'] and 'SECRET' not in d['r'] and '00112233' not in d['r']" 2>$T/e && echo "ok   secrets shown on request" || { echo "FAIL showing secrets: $(tail -1 $T/e)"; bad=1; }
curl -s "$U/a/sniff" >/dev/null; sleep .5
mosquitto_pub -p $MQ -t test/x -m '{"a":"00112233445566778899aabbccddeeff","mac":"AA:BB","token":"SECRET"}'; sleep .5
curl -s "$U/a/sniff?t=1" | python3 -c "
import sys,json;d=json.load(sys.stdin);m,t=str(d['m']),str(d['t']);assert 'AA:BB' in m and 'SECRET' not in m and '0011' not in m and 'SECRET' in t and '0011' in t" 2>$T/e && echo "ok   MQTT masking" || { echo "FAIL MQTT masking: $(tail -1 $T/e)"; bad=1; }
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"heartbeat","params":[{"did":"lumi.a1","zseq":1,"res_list":[{"res_name":"8.0.2007","value":142},{"res_name":"8.0.2036","value":"a2"}]},{"did":"lumi.a2","res_list":[{"res_name":"8.0.2007","value":30}]}]}'; sleep .5
curl -s "$U/a/link" | python3 -c "
import sys,json;l={x['did']:x for x in json.load(sys.stdin)['l']};assert len(l)==2 and l['lumi.a1']['lqi']==142 and l['lumi.a1']['parent']=='a2' and l['lumi.a2']['lqi']==30" 2>$T/e && echo "ok   Zigbee signal" || { echo "FAIL Zigbee signal: $(tail -1 $T/e)"; bad=1; }
# an unknown sensor: joins (network message), states its model, sends temperature; an oversized model name must be refused
M=00158D00000000B2; for x in "0x0000 0x0013 81B26F" "0x0104 0x0000 18010A0500420B6C756D692E77656174686572" "0x0104 0x0402 18010A00002910" "0x0104 0x0402 18020A0000291009" "0x0104 0x0000 18030A050042FF6C75"; do set -- $x
  mosquitto_pub -p $MQ -t gw/0C00000000000001/MessageReceived -m "{\"eui64\":\"0x$M\",\"clusterId\":\"$2\",\"profileId\":\"$1\",\"APSPlayload\":\"0x$3\"}"; done; sleep .5
curl -s "$U/a/link" | python3 -c "
import sys,json;x={x['did']:x for x in json.load(sys.stdin)['l']}['lumi.158d00000000b2'];assert (x['heard'],x['model'],x['cl'],x['got'],x['lost'])==(1,'lumi.weathe',['0000','0402'],3,0),x" 2>$T/e && echo "ok   device found by its messages" || { echo "FAIL device by messages: $(tail -1 $T/e)"; bad=1; }
# numbers 62-65 without a hole, a repeat, an answer with a foreign number, then 68 (66 and 67 lost), a manufacturer message 69, a restart at 05
for x in 1862 1863 1864 1865 1865 1890 1868 1C5F1169 1805; do y=0A; [ $x = 1890 ] && y=01
  mosquitto_pub -p $MQ -t gw/0C00000000000001/MessageReceived -m "{\"sourceAddress\":\"0x6881\",\"eui64\":\"0x00158D0000000001\",\"APSCounter\":\"0xF0\",\"APSPlayload\":\"0x${x}${y}00001000\"}"; done
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"report","did":"lumi.158d0000000001","rssi":-44,"zseq":5,"params":[{"res_name":"13.1.85","value":1}]}'; sleep .5
curl -s "$U/a/link" | python3 -c "
import sys,json;x={x['did']:x for x in json.load(sys.stdin)['l']}['lumi.158d0000000001'];assert (x['got'],x['lost'],x['rssi'],x['lqi'])==(7,2,-44,-1),x" 2>$T/e && echo "ok   lost messages and signal strength" || { echo "FAIL lost messages: $(tail -1 $T/e)"; bad=1; }
{ curl -s "$U/a/log?v=0"; echo; curl -s "$U/a/log?v=1"; echo; curl -s "$U/a/log?v=1&t=1"; } | python3 -c "
import sys,json;k,m,t=[json.loads(x) for x in sys.stdin];r=m['r']
assert k['hit']==1 and k['all']==2 and 'Deauthenticated by AP - AA:BB:CC:DD:EE:FF' in k['r'],k
assert m['hit']==6 and 'reason 15' in r and 'ping ok VISIBLE' in r and 'SECRET' not in r and '00 11' not in r and '0011' not in r,r
assert 't' not in m and 'SECRET' in t['t'] and 'SECRET' not in t['r']" 2>$T/e && echo "ok   connection log" || { echo "FAIL connection log: $(tail -1 $T/e)"; bad=1; }
for v in $(seq 0 7); do curl -s "$U/a/ask?v=$v"; echo; done | python3 -c "
import sys,json;a=[json.loads(x) for x in sys.stdin if x.strip()];assert len(a)==7 and all(x['ok'] for x in a),a" 2>$T/e && echo "ok   every query reaches its program" || { echo "FAIL queries: $(tail -1 $T/e)"; bad=1; }
# plays the Zigbee chip: one request, one read_rsp
timeout 8 mosquitto_sub -p $MQ -t zigbee/recv -C 4 >$T/recv & D=$!; sleep .5
curl -s "$U/a/radio?v=1" >/dev/null; wait $D
ck "Zigbee chip requests" "$(python3 -c "
import sys,json
for l in open('$T/recv'): q=json.loads(l);assert q['cmd']=='read' and q['did']=='lumi.0';print(q['params'][0]['res_name'],end=' ')")" "8.0.2024 8.0.2080 8.0.2012 8.0.2166 "
for m in '{"error_code":0,"res_name":"8.0.2024","value":15}' '{"res_name":"8.0.2080","value":"3.1_0031"}' '{"error_code":-5,"res_name":"8.0.2012"}' '{"res_name":"8.0.2166","value":{"channel":15,"netkey":"SECRET"},"error_code":0}'; do
  mosquitto_pub -p $MQ -t zigbee/send -m "{\"cmd\":\"read_rsp\",\"id\":900000,\"did\":\"lumi.0\",\"results\":[$m]}"; done; sleep .5
curl -s "$U/a/radio" | python3 -c "
import sys,json;v=json.load(sys.stdin)['v'];assert v[:3]==['15','\"3.1_0031\"','error -5'] and '\"channel\":15' in v[3] and 'SECRET' not in v[3],v" 2>$T/e && echo "ok   Zigbee chip answers" || { echo "FAIL Zigbee chip: $(tail -1 $T/e)"; bad=1; }
ck "alarm mode" "$(curl -s -X POST -H 'X-Gw: 1' "$U/do/arm?v=2" | cut -c1-8)$(curl -s "$U/a/ctl" | grep -c '"piid..:1,."code..:0,."value..:2\|"piid..:1,."value..:2')" '{"ok":1,1'
curl -s "$U/a/walk" | python3 -c "
import sys,json;w=json.load(sys.stdin)
assert ['platform','serial8250','serial8250','platform:serial8250'] in w['bus'] and w['cls']==[['tty','ttyS1','serial8250','']],w
assert w['use']==[['basic_app','ttyS1']] and w['chips']==[['gpiochip0','rtl-gpio','0','32']] and '16550A' in w['uart'],w" 2>$T/e && echo "ok   hardware walk" || { echo "FAIL hardware walk: $(tail -1 $T/e)"; bad=1; }
# a Tuya device announces itself while the scan is running
(for i in 1 2 3 4 5; do sleep .4; printf '\0\0\125\252aaaaaaaaaaaaaaaa' >/dev/udp/127.0.0.1/6667; done) &
curl -s -m 20 "$U/a/lan" | grep -q '\["127.0.0.1","tuya","Tuya"\]' && echo "ok   Tuya device" || { echo "FAIL Tuya device"; bad=1; }
curl -s "$U/a/sys" | python3 -c "
import sys,json;s=json.load(sys.stdin);assert s['model']=='lumi.gateway.mgl03' and s['buzzer']==1 and s['ver']=='$V' and 'key' not in str(s)" 2>$T/e && echo "ok   model and buzzer" || { echo "FAIL model: $(tail -1 $T/e)"; bad=1; }
for h in "127.0.0.1:$P 200" "localhost 200" "localhost:$P 200" "localhost.example.com 403" "localhostx:$P 403" "example.com 403"; do
  [ "$(curl -s -o /dev/null -w '%{http_code}' -H "Host: ${h% *}" "$U/a/methods")" = "${h#* }" ] && echo "ok   host: ${h% *}" || { echo "FAIL host: ${h% *}"; bad=1; }
done
curl -s -X POST -H 'X-Gw: 1' "$U/do/led?v=5" >/dev/null; [ "$(cat $R/sys/class/gpio/gpio{57,56,54}/value | tr -d '\n')" = 101 ] || [ "$(head -qc1 $R/sys/class/gpio/gpio{57,56,54}/value)" = 101 ] && echo "ok   LED" || { echo "FAIL LED"; bad=1; }
ck "LED state" "$(curl -s "$U/a/sys" | grep -o '"led":[-0-9]*')" '"led":5'
# Wi-Fi devices: 0 numbered properties, 1 old commands, 2 has moved, 3 no power, 4 wrong token, 5 Bluetooth, 7 a camera
j() { python3 -c "import sys,json;d=json.load(sys.stdin);print($1)"; }
dv() { curl -s -m 20 "$U/a/dev?v=$1" | j "' '.join(str(d.get(k,'-')) for k in ('ok','on','br','ct','rgb','mode','w','via'))"; }
sd() { curl -s -m 20 -X POST -H 'X-Gw: 1' "$U/do/dev?v=$1&p=$2&x=$3" | j "d['ok']"; }
ck "device list without tokens" "$(curl -s "$U/a/devs" | python3 -c "
import sys,json,hashlib;s=sys.stdin.read();d=json.loads(s);t=[hashlib.md5(b'SECRET%d'%i).hexdigest() for i in range(1,300)]
print(len(d),d[0]['name'],d[2]['plug'],'plug' in d[5],'plug' in d[7],any(x in s for x in t) or '001122' in s)")" "8 LED ágy 1 False False False"
ck "lamp state" "$(dv 0)" "1 1 80 4000 16711680 2 - 1"
ck "older lamp state" "$(dv 1)" "1 1 60 3500 - 1 - 2"
ck "plug found at its new address" "$(dv 2) $(curl -s "$U/a/dev?v=2" | j "d['ip']")" "1 1 - - - - 743 1 127.0.0.4"
ck "no power" "$(curl -s -m 20 "$U/a/dev?v=3" | j "d['ok'],d['r']")" "0 not reachable"
ck "wrong token" "$(curl -s -m 20 "$U/a/dev?v=4" | j "d['ok'],'token' in d['r']")" "0 True"
t0=$(date +%s%N); ck "wrong token is not retried at once" "$(curl -s -m 20 "$U/a/dev?v=4" | j "d['ok'],'token' in d['r']") $(( ($(date +%s%N) - t0) / 1000000 < 700 ))" "0 True 1"
ck "not controllable" "$(st -H "Cookie: gw=$K" "$U/a/dev?v=5")$(st -H "Cookie: gw=$K" "$U/a/dev?v=7")$(st -H "Cookie: gw=$K" "$U/a/dev?v=99")" 404404404
ck "lamp control" "$(sd 0 0 0)$(sd 0 1 35)$(sd 0 2 2700)$(sd 0 3 255) $(dv 0)" "1111 1 0 35 2700 255 1 - 1"
ck "older lamp control" "$(sd 1 1 20)$(sd 1 2 5000)$(sd 1 4 2) $(dv 1)" "111 1 1 7 5000 - 2 - 2"
ck "older lamp off" "$(sd 1 0 0) $(dv 1)" "1 1 0 20 5000 - 1 - 2"
ck "plug control" "$(sd 2 0 0) $(dv 2)" "1 1 0 - - - - 743 1"
ck "wrong values refused" "$(sd 0 1 0)$(sd 0 1 101)$(sd 0 2 1000)$(sd 0 9 1)$(sd 2 1 50)$(sd 1 3 5)$(sd 7 0 1)$(sd 99 0 1)$(sd 0 5 1)" 000000000
ck "device control needs the header" "$(st -X POST -H "Cookie: gw=$K" "$U/do/dev?v=0&p=0&x=1")" 403
# the layout: saved, given back, not rewritten when it is the same; anything but plain names is refused
lay() { curl -s -m 9 -X POST -H 'X-Gw: 1' --data-binary "$1" "$U/do/layout" | j "d['ok']"; }
F=$R/data/worgen-migatewaytools/gwinfo.layout; rm -f $F; L='{"g":["plugs"],"o":{"lights":["dev201"]},"h":["blt.3.0"]}'
big=$(python3 -c "print('{\"g\":['+','.join('\"dev%09d\"'%i for i in range(350))+']}')")
ck "layout" "$(curl -s "$U/a/layout")$(lay "$L")$(curl -s "$U/a/layout") $(stat -c %a $F)" "{}1$L 600"
i=$(stat -c %i $F); ck "same layout is not written again" "$(lay "$L")$([ $(stat -c %i $F) = $i ] && echo same)" 1same
ck "wrong layouts refused" "$(lay '{"g":["<b>"]}')$(lay 'x')$(lay '')$(lay "$big$big")$(curl -s "$U/a/layout")" "0000$L"
ck "long layout" "$(lay "$big")$([ "$(curl -s "$U/a/layout")" = "$big" ] && echo same)" 1same
ck "layout needs login and the header" "$(st -X POST -H 'X-Gw: 1' --data-binary "$L" "$U/do/layout")$(st -X POST -H "Cookie: gw=$K" --data-binary "$L" "$U/do/layout")" 401403; rm -f $F
# Bluetooth readings on their way to the cloud client: old and new event codes, two in one packet, properties, then nonsense that must be dropped
E() { printf '{"method":"_async.ble_event","params":{"dev":{"did":"%s","mac":"AA","pdid":1},"evt":[{"eid":%s,"edata":"%s"}],"frmCnt":1,"gwts":1},"id":1}' "$@"; }
exec 7>/dev/tcp/127.0.0.1/$CP
{ printf '{"method":"x","params":{"did":"blt.3.9","token":"SECRET"},"id":1}'; E blt.3.0 4109 ceff1f02; E blt.3.0 4106 5a; } >&7; sleep .2
{ E blt.3.1 19457 cdccac41; E blt.3.1 19458 2d; E blt.3.1 18435 64; } >&7; sleep .2
{ E blt.3.2 4100 zz; E blt.3.2 4100 ff7f; E blt.3.2 4102; E blt.3.2 19457 0000c07f; E blt.3.xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx 4106 5a; } >&7; sleep .2
printf '{"id":3,"method":"properties_changed","params":[{"did":"blt.3.3","siid":3,"piid":1001,"value":-3.25,"tid":1},{"did":"blt.3.3","siid":3,"piid":1002,"value":51,"tid":1}]}' >&7; sleep .5; exec 7>&-
ck "Bluetooth readings" "$(curl -s "$U/a/bt" | j "d['on'],[tuple(x.get(k) for k in ('did','temp','hum','bat')) for x in d['d']]")" "1 [('blt.3.0', -50, 543, 90), ('blt.3.1', 216, 450, 100), ('blt.3.3', -33, 510, None)]"
curl -s -X POST -H 'X-Gw: 1' "$U/do/logout" >/dev/null; ck "blocked after logout" "$(st -H "Cookie: gw=$K" "$U/a/sys")" 401
kill $C; wait $C 2>/dev/null; rm $R/data/worgen-migatewaytools/gwinfo.pass; $BIN -p $P -r $R -i lo -q $MQ -m $MI -c $CP 2>>$T/gwinfo.log & C=$!; sleep 1.5
ck "no login without a password file" "$(li '')$(st "$U/a/sys")" '"ok":0401'
[ -s $T/gwinfo.log ] && { cat $T/gwinfo.log; bad=1; }
[ $bad = 0 ] && echo "ALL OK" || exit 1
