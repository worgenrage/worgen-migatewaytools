#!/bin/bash
# Needs: gcc, curl, mosquitto, python3 with the cryptography package, and the right to listen to raw packets (CAP_NET_RAW) for the Bluetooth part. For the MIPS run: qemu-user-static, then MIPS=1 ./test.sh
# All temporary files go to the project's .tmp/test folder. The path is relative on purpose: the program expects short paths.
cd "$(dirname "$0")" || exit 1; [ -n "$NOBUILD" ] || sh build.sh || exit 1
# separate folder and ports, so the native and MIPS runs can run at the same time (NOBUILD=1, after one build.sh)
T=../.tmp/test$MIPS; mkdir -p $T; R=$T/fakegw; P=1810${MIPS:-0}; MQ=1888${MIPS:-5}; MI=1543${MIPS:-2}; CP=1544${MIPS:-3}
python3 ../tests/fake_gateway.py $R $MI $CP >$T/fakegw.log 2>&1 & A=$!
mosquitto -p $MQ >/dev/null 2>&1 & B=$!
sleep 1
if [ -n "$MIPS" ]; then BIN="$(command -v qemu-mipsel-static || command -v qemu-mipsel) -cpu 24Kc ./gwinfo"; else gcc -g -fsanitize=address,undefined -w -o $T/gwinfo-native gwinfo.c monocypher.c || exit 1; BIN=$T/gwinfo-native; fi
rm -rf $R/data/worgen-migatewaytools/history $R/data/worgen-migatewaytools/gwinfo.history; rm -f $R/data/worgen-migatewaytools/gwinfo.devices.* $R/tmp/gwinfo.*; $BIN -p $P -r $R -i lo -q $MQ -m $MI -c $CP 2>$T/gwinfo.log & C=$!
again() { kill $C; wait $C 2>/dev/null; $BIN -p $P -r $R -i lo -q $MQ -m $MI -c $CP 2>>$T/gwinfo.log & C=$!; for i in $(seq 50); do command curl -s -o /dev/null "http://127.0.0.1:$P/a/state" && break; sleep .1; done; }
trap 'kill $A $B $C 2>/dev/null' EXIT
sleep 2
kill -0 $A && kill -0 $B && kill -0 $C || { echo "FAIL: not everything started, see $T/*.log"; exit 1; }
U=http://127.0.0.1:$P; bad=0
ck() { [ "$2" = "$3" ] && echo "ok   $1" || { echo "FAIL $1: $2"; bad=1; }; } # name, got, expected
st() { command curl -s -o /dev/null -w '%{http_code}' "$@"; }
li() { command curl -s -D $T/hdr -X POST -H 'X-Gw: 1' -H "X-Pw: $1" "$U/do/login" | grep -o '"ok":[01]'; }
W=$R/data/worgen-migatewaytools; PW='t%C3%A9st%20p%C3%A4ssword%3A%201%25'
# is the password, a token or a name of the fake gateway readable in the stored files?
plain() { python3 -c "
import glob,hashlib
s=['tést pässword','NAME:','TOKEN','yeelink','Camera']+[hashlib.md5(b'SECRET%d'%i).hexdigest() for i in range(1,300)]
for f in glob.glob('$W/gwinfo.[pd]*'):
  b=open(f,'rb').read().lower()
  for x in s:
    if x.encode().lower() in b or (len(x)==32 and bytes.fromhex(x) in b): print('READABLE',f,x[:8])"; }
ck "old password and list encrypted at startup" "$(plain)$(head -c 9 $W/gwinfo.pass)$(head -c 7 $W/gwinfo.devices)$(stat -c %a $W/gwinfo.pass $W/gwinfo.devices | tr '\n' ' ')$(ls $W | grep -c 'new$\|bak')" '$gwinfo1$GWLIST1600 600 0'
ck "state before login" "$(command curl -s "$U/a/state")" '{"new":0,"r":""}'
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
# batteries: voltage in a heartbeat, percent only, nonsense
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"heartbeat","params":[{"did":"lumi.a1","res_list":[{"res_name":"8.0.2008","value":3045},{"res_name":"8.0.2001","value":88}]},{"did":"lumi.a2","res_list":[{"res_name":"8.0.2001","value":41}]},{"did":"lumi.158d0000000001","res_list":[{"res_name":"8.0.2008","value":99999},{"res_name":"8.0.2001","value":0}]}]}'; sleep .5
ck "button batteries" "$(curl -s "$U/a/link" | j "[(x.get('bat'),x.get('mv')) for x in sorted(d['l'],key=lambda x:x['did']) if x['did'] in ('lumi.a1','lumi.a2','lumi.158d0000000001')]")" "[(None, None), (69, 3045), (41, None)]"
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"report","did":"lumi.a2","params":[{"res_name":"8.0.2008","value":2600}]}'; sleep .5
ck "empty battery" "$(curl -s "$U/a/link" | j "[x['bat'] for x in d['l'] if x['did']=='lumi.a2']")" "[0]"
# signal strength: known devices, one without a reading, impossible values; the time of the reading must not change
exec 7>/dev/tcp/127.0.0.1/$CP; b0=$(curl -s "$U/a/bt" | j "d['d'][0]['t']"); sleep 1.1
printf '{"method":"_sync.ble_keep_alive","params":[{"did":"blt.3.0","rssi":-71},{"did":"blt.3.8","rssi":-90},{"did":"blt.3.1","rssi":5},{"did":"blt.3.3"},{"rssi":-3},{"did":"123","rssi":-50}],"id":9}' >&7; sleep .5; exec 7>&-
ck "Bluetooth signal strength" "$(curl -s "$U/a/bt" | j "[(x['did'],x.get('temp'),x.get('rssi')) for x in d['d']],d['d'][0]['t']==$b0")" "[('blt.3.0', -50, -71), ('blt.3.1', 216, None), ('blt.3.3', -33, None), ('blt.3.8', None, -90)] True"
# settings: upload, backups, password
cat > $T/up.py <<'E'
import sys, hashlib
tok = lambda i: hashlib.md5(b"SECRET%d" % i).hexdigest()
def b(n, i, ip, t, m, x=""): return f"   ---------\n   NAME:     {n}\n   ID:       {i}\n{x}   MAC:      AA:BB:CC:00:00:01\n   IP:       {ip}\n   TOKEN:    {t}\n   MODEL:    {m}\n"
h = 'Devices found for server "de" @ home "1":\n'
k = sys.argv[1]
if k == "a": print(h + b("LED ágy", 201, "127.0.0.2", tok(201), "yeelink.light.color5") + b("LED fixed: token", 205, "127.0.0.6", tok(205), "yeelink.light.color5").replace("\n", "\r\n") + b("New one", 250, "127.0.0.77", tok(250), "yeelink.light.color5")
  + b("My gateway", 111, "127.0.0.1", tok(251), "lumi.gateway.mgl03") + b("TH", "blt.3.77", "1.2.3.4", "00112233445566778899aabb", "miaomiaoce.sensor_ht.o2", "   BLE KEY:  " + tok(252) + "\n") + b("Bad", '1","x":"', "1.2.3.4", tok(253), "x"))
if k == "many": print(h + "".join(b("D%d" % i, 1000 + i, "10.0.0.1", tok(i), "a.b.c") for i in range(int(sys.argv[2]))))
if k == "long": print(h + b("é" * 60, 260, "127.0.0.78", tok(260), "a.b.c") + b("x" * 62 + "é", 261, "127.0.0.79", tok(261), "a.b.c"))
E
upl() { python3 $T/up.py $2 $3 | curl -s -m 25 -X POST -H 'X-Gw: 1' --data-binary @- "$U/do/devs?v=$1" >$T/up.json; j "${4:-[d[k] for k in ('ok','new','upd','same','bad')]}" <$T/up.json; }
names() { curl -s "$U/a/devs" | j "len(d),[x['name'] for x in d if x['id'] in ('201','205','250')]"; }
baks() { curl -s "$U/a/baks" | j "d['bad'],[x['n'] for x in d['b']]"; }
m0=$(md5sum <$W/gwinfo.devices)
ck "upload: preview" "$(upl 0 a) $(names) $(baks) $([ "$m0" = "$(md5sum <$W/gwinfo.devices)" ] && echo unchanged)" "[1, 3, 1, 1, 1] 8 ['LED ágy', 'LED new token'] 0 [] unchanged"
ck "upload: preview without secrets" "$(python3 -c "
import hashlib;s=open('$T/up.json').read();print(sum(hashlib.md5(b'SECRET%d'%i).hexdigest() in s for i in range(1,300)))")" 0
ck "upload: saved" "$(upl 1 a) $(names) $(baks)" "[1, 3, 1, 1, 1] 11 ['LED ágy', 'LED fixed: token', 'New one'] 0 [8]"
ck "upload: new token works at once" "$(dv 4)" "1 1 - - - - - 1"
ck "the gateway's own token and Bluetooth keys are not kept" "$(curl -s "$U/a/devs" | j "[x['tok'] for x in d if x['id'] in ('111','blt.3.77')]")" "[0, 0]"
ck "upload: the same again changes nothing" "$(upl 1 a) $(baks)" "[1, 0, 0, 5, 1] 0 [8]"
ck "upload: wrong files refused" "$(for x in 'hello' '' "NAME: x" $'NAME: x\nID: a b'; do printf '%s' "$x" | curl -s -X POST -H 'X-Gw: 1' --data-binary @- "$U/do/devs?v=1" | j "d['ok']"; done | tr -d '\n')$(upl 1 many 129 "d['ok']")$(upl 1 many 120 "d['ok']") $(names)" "000000 11 ['LED ágy', 'LED fixed: token', 'New one']"
ck "upload: long names" "$(upl 1 long) $(curl -s "$U/a/devs" | j "[(len(x['name']),x['name'][-1]) for x in d[-2:]]")" "[1, 2, 0, 0, 0] [(31, 'é'), (62, 'x')]"
ck "upload: 128 devices" "$(upl 1 many 115) $(names)" "[1, 115, 0, 0, 0] 128 ['LED ágy', 'LED fixed: token', 'New one']"
ck "stored files are not readable" "$(plain)$(ls $W | grep -c 'new$')" 0
I=$(curl -s "$U/a/devs" | j "[x['i'] for x in d if x['id']=='250'][0]")
ck "a page with an old list cannot reach the wrong device" "$(st -H "Cookie: gw=$K" "$U/a/dev?v=0&d=202")$(curl -s -X POST -H 'X-Gw: 1' "$U/do/devdel?v=$I&d=201" | j "d['ok']")$(curl -s -X POST -H 'X-Gw: 1' "$U/do/dev?v=0&d=202&p=0&x=1" | j "d['ok']")" 40400
ck "remove a device" "$(curl -s -X POST -H 'X-Gw: 1' "$U/do/devdel?v=$I&d=250" | j "d['ok']") $(names) $(baks)" "1 127 ['LED ágy', 'LED fixed: token'] 0 [128, 13, 11, 8]"
rs() { curl -s -X POST -H 'X-Gw: 1' "$U/do/restore?v=$1&t=$(curl -s "$U/a/baks" | j "[x['t'] for x in d['b'] if x['i']==$1][0]+$2")" | j "d['ok']"; }
ck "backup restored" "$(rs 4 0) $(names) $(baks)" "1 8 ['LED ágy', 'LED new token'] 0 [127, 128, 13, 11, 8]"
ck "only five backups" "$(rs 4 0) $(names) $(baks) $(ls $W | grep -c bak)" "1 11 ['LED ágy', 'LED fixed: token', 'New one'] 0 [8, 127, 128, 13, 11] 5"
ck "a backup that has moved on is refused" "$(rs 1 1)" 0
np() { command curl -s -m 30 -D $T/hdr -X POST -H 'X-Gw: 1' -H "Cookie: gw=$K" -H "X-Pw: $1" -H "X-New: $2" "$U/do/pass" | j "d['ok'],d['r']"; }
key() { K=$(sed -n 's/^Set-Cookie: gw=\([0-9a-f]*\);.*/\1/p' $T/hdr); }
N='new%20p%C3%A4ss%3A%25%2B1'
ck "change password: too short, then wrong" "$(np "$PW" short) $(np wrong%20one long-enough-1)" "0 The new password has to be at least 10 characters long. 0 Wrong password."; sleep 2.2
m0=$(md5sum <$W/gwinfo.devices); O=$K
ck "change password" "$(np "$PW" "$N")" "1 "; key
ck "this browser stays, the others are out" "$(st -H "Cookie: gw=$K" "$U/a/sys")$(st -H "Cookie: gw=$O" "$U/a/sys")" 200401
ck "the list is not touched by it" "$([ "$m0" = "$(md5sum <$W/gwinfo.devices)" ] && echo same) $(names)" "same 11 ['LED ágy', 'LED fixed: token', 'New one']"
# history: what has been collected so far is still in memory
hi() { curl -s "$U/a/$1" | j "$2"; }; ID() { hi history "[x[0] for x in d['d'] if x[1]=='$1'][0]"; }
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"report","did":"lumi.c3","params":[{"res_name":"0.1.85","value":-1234},{"res_name":"0.2.85","value":4567},{"res_name":"3.1.85","value":1},{"res_name":"13.2.85","value":2},{"res_name":"0.12.85","value":5},{"res_name":"13"}]}'
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"report","did":"lumi.0","params":[{"res_name":"13.1.85","value":1}]}'
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"report","did":"bad id/..","params":[{"res_name":"13.1.85","value":1}]}'; sleep .5
C3=$(ID lumi.c3); HT0=$(($(date +%s) / 600 * 600 - 6000)); HQ="d=lumi.c3&f=$HT0&w=600&n=12"
HEXP="[[-123, -123], [457, 457], 2] [[1, 40, 0], [$C3, 17, 257], [$C3, 16, 258]]"
hck() { echo "$(hi "hist?v=$C3&$HQ" "[[d['s'][k]['lo'],d['s'][k]['hi']] for k in ('temp','hum')]+[d['s']['ev']['n']]") $(hi "events?v=$C3&d=lumi.c3" "[[1 if x[3]==40 else x[2],x[3],0 if x[3]==40 else x[4]] for x in d['e']][::-1]")"; }
ck "history: values and events of a sensor" "$(hck)" "$HEXP"
ck "history: unusable IDs are not stored" "$(hi history "[x[1] for x in d['d'] if x[1]=='lumi.0' or ' ' in x[1]]")" "[]"
ck "history: what was switched here" "$(hi "events?k=4" "[x[3:] for x in d['e']][::-1][:6]") $(hi "events?k=4" "len([x for x in d['e'] if x[3]==54])")" "[[54, 2], [48, 0], [49, 35], [50, 2700], [51, 0], [49, 20]] 1"
ck "history: older events" "$(hi "events?b=$(hi events "d['e'][2][0]")" "d['e'][0][0]")" "$(hi events "d['e'][3][0]")"
ck "history: wrong questions refused" "$(st -H "Cookie: gw=$K" "$U/a/hist?v=$C3&d=lumi.a1&f=$HT0&w=600&n=12")$(st -H "Cookie: gw=$K" "$U/a/hist?v=199&f=$HT0&w=600&n=12")$(st -H "Cookie: gw=$K" "$U/a/hist?v=$C3&f=$HT0&w=0&n=12")$(st -H "Cookie: gw=$K" "$U/a/hist?v=$C3&f=$HT0&w=600&n=9999")$(st -H "Cookie: gw=$K" "$U/a/events?v=199")" 404404404404404
ck "history: nothing on flash yet but the list of devices" "$(ls $W/history)" devices
RN=$(hi rec "len(d['r'])")
LB=$(curl -s "$U/a/link" | j "[(x['did'],x.get('bat'),x.get('mv'),0,True) for x in sorted(d['l'],key=lambda x:x['did']) if x['did'] in ('lumi.a1','lumi.a2')]"); case "$LB" in *"69, 3045"*) ;; *) LB="no battery before the restart";; esac
again
ck "old password refused after a restart" "$(li "$PW")" '"ok":0'; sleep 2.2
ck "new password works after a restart" "$(li "$N")" '"ok":1'; key
ck "list and backups from before can still be opened" "$(names) $(baks) $(dv 0)" "11 ['LED ágy', 'LED fixed: token', 'New one'] 0 [8, 127, 128, 13, 11] 1 0 35 2700 255 1 - 1"
ck "last Bluetooth readings survive a restart" "$(curl -s "$U/a/bt" | j "[tuple(x.get(k) for k in ('did','temp','hum','bat','rssi')) for x in d['d']]")" "[('blt.3.0', -50, 543, 90, -71), ('blt.3.1', 216, 450, 100, None), ('blt.3.3', -33, 510, None, None), ('blt.3.8', None, None, None, -90)]"
ck "button batteries and signal survive a restart" "$(curl -s "$U/a/link" | j "[(x['did'],x.get('bat'),x.get('mv'),x['got'],x['ago']<99) for x in sorted(d['l'],key=lambda x:x['did']) if x['did'] in ('lumi.a1','lumi.a2')]")" "$LB"
ck "history: written when it stops, readable only by the owner" "$(ls $W/history | tr '\n' ' ')$(stat -c %a $W/history $W/history/00000 | tr '\n' ' ')$(( $(stat -c %s $W/history/00000) % 8 ))" "00000 devices 700 600 0"
ck "history: the same after a restart" "$(hck)" "$HEXP"
ck "history: every record is there, with stop and start" "$(hi rec "len(d['r'])-$RN,[x[2] for x in d['r']][-2:],d['next'],d['end']==len(d['r'])")" "2 [34, 33] -1 True"
hs() { curl -s -X POST -H 'X-Gw: 1' "$U/do/$1" | j "d['ok']"; }
ck "history: settings" "$(hs 'history?v=16&x=5')$(hs 'history?v=3&x=7')$(hs 'history?v=11&x=1') $(hi history "d['on'],d['mb']") $(cat $W/gwinfo.history)" "001 11 1 11 1"
mosquitto_pub -p $MQ -t zigbee/send -m '{"cmd":"report","did":"lumi.c3","params":[{"res_name":"13.1.85","value":1}]}'; sleep .5
ck "history: button presses switched off" "$(hck)" "$HEXP"
ck "history needs login and the header" "$(st "$U/a/rec")$(st "$U/a/events")$(st "$U/a/history")$(st -X POST -H 'X-Gw: 1' "$U/do/histdel?v=1")$(st -X POST -H "Cookie: gw=$K" "$U/do/histdel?v=1")" 401401401401403
# six full files (1.5 MB) and one with half a record at the end; the limit is 1 MB
kill $C; wait $C 2>/dev/null; python3 - "$W/history" <<'E'
import struct,sys,time
n=int(time.time())
for c in range(1,8): open(f"{sys.argv[1]}/{c:05}","wb").write(b"".join(struct.pack("<IBBh",n-(8*32768-c*32768-i)*12,1,1,200+c) for i in range(32768 if c<7 else 1001))+(b"xyz" if c==7 else b""))
E
again; li "$N" >/dev/null; key
ck "history: the oldest files go first" "$(hs 'history?v=15&x=1') $(hi history "d['mb'],d['used']<=1<<20") $(ls $W/history | tr '\n' ' ')" "1 1 True 00004 00005 00006 00007 devices "
ck "history: read in pieces" "$(python3 - "$U" "$K" <<'E'
import json,sys,urllib.request as u
at=0;n=0;k=0
while at>=0:
    d=json.load(u.urlopen(u.Request(f"{sys.argv[1]}/a/rec?v={at}",headers={"Cookie":"gw="+sys.argv[2]})));n+=len(d["r"]);at=d["next"];k+=1
print(n==d["end"]-d["first"],k>20)
E
)" "True True"
ck "history: half a record does no harm" "$(hi "events?k=2" "d['e'][0][0]==7*32768+1001,d['e'][0][3]")" "True 33"
ck "history: lowest and highest" "$(hi "hist?v=1&f=$(($(date +%s)-2592000))&w=10800&n=240" "d['s']['temp']['lo'],d['s']['temp']['hi']")" "204 207"
ck "history: deleted" "$(hs 'histdel?v=1') $(ls $W/history) $(hi history "d['n'],d['d'],d['used']")" "1  0 [] 0"
ck "log out of this browser only" "$(curl -si -X POST -H 'X-Gw: 1' "$U/do/logout?v=2" | tr -d '\r' | grep -cE '^Set-Cookie: gw=; .*Max-Age=0|^\{"ok":1,"r":""\}$')$(st -H "Cookie: gw=$K" "$U/a/sys")$(st -X POST -H 'X-Gw: 1' -H 'Cookie: gw=x' "$U/do/logout?v=2")" 2200401
curl -s -X POST -H 'X-Gw: 1' "$U/do/logout" >/dev/null; ck "blocked after logout" "$(st -H "Cookie: gw=$K" "$U/a/sys")$(st -X POST -H 'X-Gw: 1' "$U/do/devs?v=1")$(st -X POST -H 'X-Gw: 1' "$U/do/pass")$(st "$U/a/baks")" 401401401401
ck "a first password cannot be set when there is one" "$(command curl -s -X POST -H 'X-Gw: 1' -H 'X-Pw: attacker-1234' "$U/do/setup" | j "d['ok']")" 0
# a damaged list, a damaged password file, a forgotten password, a fresh start
printf X | dd of=$W/gwinfo.devices bs=1 seek=100 conv=notrunc 2>/dev/null
ck "login with a damaged list" "$(li "$N")" '"ok":1'; key
ck "damaged list is reported, a backup helps" "$(names) $(baks) $(rs 5 0) $(names)" "0 [] 1 [8, 127, 128, 13, 11] 1 11 ['LED ágy', 'LED fixed: token', 'New one']"
sed -i 's/.$/x/' $W/gwinfo.pass; again
ck "damaged password file" "$(li "$N") $(command curl -s "$U/a/state" | j "d['new'],'damaged' in d['r']")" '"ok":0 0 True'
sed -i '/is damaged/d' $T/gwinfo.log
echo 'forgotten, so new' > $W/gwinfo.pass
ck "forgotten password: a new one in plain text" "$(li 'forgotten%2C%20so%20new') $(head -c 9 $W/gwinfo.pass)" '"ok":1 $gwinfo1$'; key
ck "forgotten password: the old list stays shut, a new one can be uploaded" "$(baks) $(upl 1 a) $(baks)" "1 [-2, -2, -2, -2, -2] [1, 5, 0, 0, 1] 0 [-2, -2, -2, -2, -2]"
rm -r "${W:?}"; again
ck "fresh start" "$(command curl -s "$U/a/state") $(st "$U/a/sys") $(li '') $(ls $W 2>/dev/null | grep -v ^history)" '{"new":1,"r":""} 401 "ok":0 '
su() { command curl -s -D $T/hdr -X POST -H 'X-Gw: 1' -H "X-Pw: $1" "$U/do/setup" | j "d['ok']"; }
ck "first password" "$(su 123456789)$(st -X POST -H 'X-Pw: 1234567890' "$U/do/setup")$(su 1234567890)" 04031; key
ck "logged in at once, and it cannot be set again" "$(st -H "Cookie: gw=$K" "$U/a/sys")$(command curl -s -X POST -H 'X-Gw: 1' -H 'X-Pw: another-one-1' "$U/do/setup" | j "d['ok']") $(stat -c %a $W $W/gwinfo.pass | tr '\n' ' ')" "2000 700 600 "
ck "first upload" "$(baks) $(upl 1 a) $(baks) $(dv 0)" "0 [] [1, 5, 0, 0, 1] 0 [] 1 0 35 2700 255 1 - 1"
KNOWN='Z up [0-9dhm]* \(gwinfo [0-9.]* started\|stopped\|login\|wrong password\|password changed\|first password chosen\|device list saved\|restoring a backup\|every browser logged out\|(the same\)'
ck "nothing unexpected in the messages" "$(grep -v "$KNOWN" $T/gwinfo.log)" ""
[ $bad = 0 ] && echo "ALL OK" || exit 1
