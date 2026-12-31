#!/bin/sh
set -e
T="$(cd .. && pwd)/.tmp"; mkdir -p "$T/zig"; export TMPDIR="$T" ZIG_GLOBAL_CACHE_DIR="$T/zig" ZIG_LOCAL_CACHE_DIR="$T/zig"
python3 -c "
import gzip;d=gzip.compress(open('index.html','rb').read(),9,mtime=0)
open('page.h','w').write('static const unsigned char PAGE[]={'+','.join(map(str,d))+'};\n');print('page:',len(d))"
CC="python3 -m ziglang cc -target mipsel-linux-musleabi -mcpu=mips32r2+soft_float -ffunction-sections -Wall -Wextra"
$CC -O2 -c -o "$T/monocypher.o" monocypher.c # for speed: a login takes long enough
$CC -Os -static -s -Wno-unused-parameter -Wl,--gc-sections -o gwinfo gwinfo.c "$T/monocypher.o"
ls -l gwinfo; file gwinfo
