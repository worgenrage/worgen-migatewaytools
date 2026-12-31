"""Keeps only what the kernel loads (strip leaves 36 kB of MIPS debug data behind) and lists the functions, to look up the addresses of a crash report."""
import os, struct, sys
src, dst, lst = sys.argv[1:]
b = bytearray(open(src, "rb").read())
assert b[:6] == b"\x7fELF\x01\x01", "not a 32-bit little-endian program"
ph, sh = struct.unpack_from("<II", b, 28)
phn, = struct.unpack_from("<H", b, 44)
shn, = struct.unpack_from("<H", b, 48)
sec = [struct.unpack_from("<10I", b, sh + 40 * i) for i in range(shn)]
f = set()
for s in sec:
    if s[1] == 2:  # symbol table
        names = sec[s[6]][4]
        for o in range(s[4], s[4] + s[5], 16):
            n, addr, size, info = struct.unpack_from("<IIIB", b, o)
            if info & 15 == 2 and size: f.add((addr, size, b[names + n:b.index(0, names + n)].decode()))
assert f, "no function names"
open(lst, "w").write("".join("%08x %5d %s\n" % x for x in sorted(f)))
seg = [struct.unpack_from("<8I", b, ph + 32 * i) for i in range(phn)]
end = max(x[1] + x[4] for x in seg if x[4])
struct.pack_into("<I", b, 32, 0)  # no section headers
struct.pack_into("<HH", b, 48, 0, 0)
open(dst, "wb").write(b[:end])
os.chmod(dst, 0o755)
