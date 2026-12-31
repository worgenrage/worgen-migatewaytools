#!/bin/sh
set -e
T="$(cd .. && pwd)/.tmp"; mkdir -p "$T/zig"; export TMPDIR="$T" ZIG_GLOBAL_CACHE_DIR="$T/zig" ZIG_LOCAL_CACHE_DIR="$T/zig"
python3 -c "
import gzip;d=gzip.compress(open('index.html','rb').read(),9,mtime=0)
open('page.h','w').write('static const unsigned char PAGE[]={'+','.join(map(str,d))+'};\n');print('page:',len(d))"
# no unwind tables (C does not need them); -g only names the functions, strip.py drops all of it; -fwrapv: the millisecond counter wraps around after 25 days
CC="python3 -m ziglang cc -target mipsel-linux-musleabi -mcpu=mips32r2+soft_float -ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables -fwrapv -Wall -Wextra"
$CC -O2 -DBLAKE2_NO_UNROLLING -c -o "$T/monocypher.o" monocypher.c # -O2: a login takes long enough. The other one is Monocypher's own option for small devices
$CC -Os -g -static -Wno-unused-parameter -Wl,--gc-sections -o "$T/gwinfo.full" gwinfo.c "$T/monocypher.o"
python3 strip.py "$T/gwinfo.full" gwinfo gwinfo.map
ls -l gwinfo; file gwinfo
