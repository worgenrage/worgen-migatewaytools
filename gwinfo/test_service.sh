#!/bin/bash
# Running as a service: start, stop, crash, hang, log. Needs the same tools as test.sh; MIPS=1 tests the program for the gateway.
cd "$(dirname "$0")" || exit 1
T=../.tmp/svc$MIPS; mkdir -p "$T"; R=$T/root; P=1812${MIPS:-0}; bad=0
rm -rf "${R:?}"; mkdir -p "$R/tmp" "$R/data"
# a short limit for the hang, so the test does not take minutes
if [ -n "$MIPS" ]; then
	Z="$(cd .. && pwd)/.tmp"; export TMPDIR="$Z" ZIG_GLOBAL_CACHE_DIR="$Z/zig" ZIG_LOCAL_CACHE_DIR="$Z/zig"
	python3 -m ziglang cc -target mipsel-linux-musleabi -mcpu=mips32r2+soft_float -DHANG=5 -DHFLUSH=3 -DHTICK=2 -Os -w -static -s -fwrapv -o $T/gwinfo gwinfo.c monocypher.c || exit 1
	BIN="$(command -v qemu-mipsel-static || command -v qemu-mipsel) -cpu 24Kc $T/gwinfo"
else gcc -g -fsanitize=address,undefined -DHANG=5 -DHFLUSH=3 -DHTICK=2 -w -o $T/gwinfo gwinfo.c monocypher.c || exit 1; BIN=$T/gwinfo; fi
G() { $BIN -p $P -r $R -i lo -q 1 -m 1 -c 1 "$@" 2>&1; }
ck() { [ "$2" = "$3" ] && echo "ok   $1" || { echo "FAIL $1: $2"; bad=1; }; }
has() { case "$2" in *"$3"*) echo "ok   $1";; *) echo "FAIL $1: $2"; bad=1;; esac; }
U=http://127.0.0.1:$P; W=$R/data/worgen-migatewaytools; L=$W/gwinfo.log
sup() { G --status | sed -n 's/.*process \([0-9]*\),.*/\1/p'; }
kid() { cat /proc/$1/task/$1/children 2>/dev/null | tr -d ' '; }
up() { for i in $(seq 80); do curl -s -o /dev/null -m 1 $U/a/state && return; sleep .1; done; echo "does not answer"; }
newkid() { for i in $(seq 150); do k=$(kid $S); [ -n "$k" ] && [ "$k" != "$1" ] && { echo "$k"; return; }; sleep .1; done; }
trap 'G --stop >/dev/null; [ -n "$FG" ] && kill $FG 2>/dev/null' EXIT

ck "status and stop when it is not running" "$(G --status; echo $?; G --stop; echo $?)" "gwinfo is not running.
3
gwinfo is not running.
1"
ck "unknown option" "$(G -x >/dev/null; echo $?)$(G -d extra >/dev/null; echo $?)" 22
ck "help" "$(G --help | grep -c -- '--restart\|--stop\|-d ')" 3
t=$(date +%s%N); O=$(G -d </dev/null); e=$?; t=$((($(date +%s%N) - t) / 1000000)); S=$(sup)
ck "-d starts and gives the terminal back" "$e$([ $t -lt 6000 ] && echo quick)" 0quick; has "and says so" "$O" "is running as a service, process $S."
has "status" "$(G --status)" "is running as a service"
ck "status code" "$(G --status >/dev/null; echo $?)" 0
K=$(kid $S)
ck "own session, no terminal" "$(ps -o sid= -p $S | tr -d ' ')$(readlink /proc/$S/fd/0 /proc/$K/fd/0 /proc/$K/fd/1 /proc/$K/fd/2 | sort -u)" "$S/dev/null"
ck "a second one is refused" "$(G -d; echo $?)" "gwinfo: it is already running. See gwinfo --status
1"
has "also in the terminal" "$(G)" "already running"
ck "the first one is unharmed" "$(sup)$(kid $S)" "$S$K"
has "log: start" "$(cat $L)" " gwinfo $($BIN -v | cut -d' ' -f2) started on port $P"
ck "log: only the owner may read it" "$(stat -c %a $L)" 600
# password, page
H="X-Gw: 1"; PWD1='S3cret-passw0rd'
curl -s -D $T/hdr -X POST -H "$H" -H "X-Pw: $PWD1" $U/do/setup >/dev/null; C=$(sed -n 's/.*gw=\([^;]*\);.*/\1/p' $T/hdr | tr -d '\r'); c() { curl -s -H "$H" -H "Cookie: gw=$C" "$@"; }
printf 'NAME: Secretlamp\nID: 123456789\nIP: 127.0.0.1\nMODEL: yeelink.light.color1\nTOKEN: 00112233445566778899aabbccddeeff\n' > $T/list
c -X POST --data-binary @$T/list "$U/do/devs?v=1" >/dev/null
ck "list uploaded" "$(ls $W | grep -c devices)" 1
curl -s -X POST -H "$H" -H 'X-Pw: wr0ng-attempt' $U/do/login >/dev/null; sleep 2.1
curl -s -X POST -H "$H" -H 'X-Pw: wr0ng-attempt' $U/do/login >/dev/null
sys() { c $U/a/sys | python3 -c "import json,sys;d=json.load(sys.stdin);print(*[d[k] for k in sys.argv[1:]])" "$@"; }
ck "the page knows about the service" "$(sys svc rest)" "1 0"
ck "log on the page only after login" "$(curl -s -o /dev/null -w '%{http_code}' "$U/a/log?v=2")" 401
has "log on the page" "$(c "$U/a/log?v=2")" "first password chosen from 127.0.0.1"
# history: written regularly; Wi-Fi drops from the kernel log
printf '<4>[5.000000] wlan0: Roaming...\n<4>[6.000000] [RTKNL][wlan0][realtek_cfg80211_add_key] --- \n' > $R/kmsg; sleep 2.5
m=$(cut -d. -f1 /proc/uptime); printf '<4>[%d.100000] wlan0: Roaming...\n<4>[%d.200000] SSID BSSID\n<4>[%d.900000] [RTKNL][wlan0][realtek_cfg80211_add_key] --- \n' $((m+1)) $((m+2)) $((m+3)) >> $R/kmsg
for i in 1 2 3 4; do c $U/a/state >/dev/null; sleep 2; done
ck "history: one Wi-Fi drop with its length" "$(c "$U/a/events" | python3 -c "import json,sys;print([x[3:] for x in json.load(sys.stdin)['e'] if x[3]==37])")" "[[37, 3]]"
ck "history: written without stopping" "$([ -s $W/history/00000 ] && echo yes)" yes
# restart button
ck "restart needs a login and the header" "$(curl -s -o /dev/null -w '%{http_code}' -X POST -H "$H" $U/do/restart)$(curl -s -o /dev/null -w '%{http_code}' -X POST -H "Cookie: gw=$C" $U/do/restart)" 401403
ck "restart button answers" "$(c -X POST $U/do/restart)" '{"ok":1,"r":""}'
K2=$(newkid $K); up; ck "new process, same supervisor" "$(sup)$([ "$K2" != "$K" ] && echo new)" "${S}new"
login() { curl -s -D $T/hdr -X POST -H "$H" -H "X-Pw: $PWD1" $U/do/login | grep -o '"ok":[01]'; C=$(sed -n 's/.*gw=\([^;]*\);.*/\1/p' $T/hdr | tr -d '\r'); }
login >/dev/null; ck "not counted as a fault" "$(sys rest last)" "0 "
# crash
kill -SEGV $K2; K3=$(newkid $K2); up; login >/dev/null
ck "comes back after a crash" "$(sys rest | cut -d' ' -f1)$([ -n "$K3" ] && echo new)" 1new
has "log: the crash with its place" "$(cat $L)" "crashed: Segmentation fault at 0x"
ck "history: why it was started" "$(c "$U/a/events" | python3 -c "import json,sys;print([x[4] for x in json.load(sys.stdin)['e'] if x[3]==33][:2])")" "[1, 2]"
has "the page shows why" "$(sys last)" "crashed: Segmentation fault"
has "log: the pause" "$(cat $L)" "starting again in 1 s"
# hang
kill -STOP $K3; t=$(date +%s); K4=$(newkid $K3); t=$(($(date +%s) - t)); up
ck "a hung program is replaced" "$([ -n "$K4" ] && [ $t -ge 4 ] && [ $t -le 14 ] && echo yes || echo "$t s")" yes
has "log: the hang" "$(cat $L)" "it did not respond; "
has "the pause grows" "$(cat $L)" "starting again in 2 s"
kill -KILL $K4; K5=$(newkid $K4); up; has "killed from outside" "$(cat $L)" "killed: Killed (perhaps by the kernel, for lack of memory); starting again in 4 s"
# log: size, contents
python3 -c "
import sys;f=open('$L','a')
while f.tell()<65500: f.write('2000-01-01 00:00:00Z up 0d00h00m filler\n')"
sleep 1; curl -s -X POST -H "$H" -H 'X-Pw: wr0ng-attempt' $U/do/login >/dev/null
ck "log turned over at 64 kB" "$([ $(stat -c %s $L.1) -le 65600 ] && [ $(stat -c %s $L) -lt 500 ] && echo yes) $(ls $W | grep -c log)" "yes 2"
ck "no secret in the log" "$(cat $L $L.1 | grep -ciE "$PWD1|wr0ng|Secretlamp|123456789|00112233|$C")" 0
# supervisor killed: the program goes too, and it can be started again
kill -KILL $S; sleep 1.5; ck "nothing is left without the supervisor" "$(G --status; curl -s -m 1 -o /dev/null $U/ || echo closed)" "gwinfo is not running.
closed"
has "restart also starts it" "$(G --restart)" "is running as a service"; S2=$(sup)
has "restart replaces it" "$(G --restart)" "is running as a service"; S=$(sup); ck "with a new supervisor" "$([ -n "$S" ] && [ "$S" != "$S2" ] && echo yes)" yes
K=$(kid $S); G --stop >/dev/null; ck "stop ends both" "$(kill -0 $S 2>/dev/null; echo $?)$(kill -0 $K 2>/dev/null; echo $?)" 11
has "log: stop" "$(tail -1 $L)" " stopped"
# port in use
python3 -c "
import socket,time;s=socket.socket();s.setsockopt(1,2,1);s.bind(('0.0.0.0',$P));s.listen();time.sleep(4)" & X=$!; sleep .5
O=$(G -d; echo $?); has "port in use is reported at once" "$O" "port $P cannot be used: "; ck "and it does not stay behind" "${O: -1}$(G --status)" "1gwinfo is not running."; wait $X
# a missing password file with a device list
cp $W/gwinfo.pass $T/pass; rm $W/gwinfo.pass; G -d >/dev/null
setup() { curl -s -X POST -H "$H" -H 'X-Pw: attacker-1234' $U/do/setup | grep -o '"ok":[01]'; }
has "password file missing: explained" "$(curl -s $U/a/state)" '{"new":0,"r":"gwinfo.pass is missing, but there is a device list.'
ck "nobody can choose a password on the page" "$(setup) $(ls $W/gwinfo.pass 2>/dev/null)" '"ok":0 '
mv $W/gwinfo.devices $W/gwinfo.devices.bak3; ck "a backup alone counts too" "$(setup)" '"ok":0'; mv $W/gwinfo.devices.bak3 $W/gwinfo.devices
cp $T/pass $W/gwinfo.pass; ck "putting the file back helps" "$(login)" '"ok":1'
G --stop >/dev/null
# in the terminal
$BIN -p $P -r $R -i lo -q 1 -m 1 -c 1 2>$T/fg.log & FG=$!; up; has "status knows it is in a terminal" "$(G --status)" "in a terminal"
login >/dev/null; has "no restart button there" "$(c -X POST $U/do/restart)" '"ok":0'
kill -INT $FG; wait $FG; ck "Ctrl+C ends it cleanly" "$?$(grep -c 'stopped$' $T/fg.log)" 01; FG=
[ $bad = 0 ] && echo "ALL OK" || exit 1
