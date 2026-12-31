/* MD5 and AES-128, needed by the local protocol of Xiaomi Wi-Fi devices */
static void md5(const u8 *m, size_t len, u8 d[16]) {
	static const u8 S[] = {7,12,17,22,5,9,14,20,4,11,16,23,6,10,15,21};
	static const u32 K[] = {
	0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
	0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
	0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
	0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
	u32 h[4] = {0x67452301,0xefcdab89,0x98badcfe,0x10325476};
	size_t tot = (len + 8) / 64 * 64 + 64;
	for (size_t o = 0; o < tot; o += 64) {
		u32 w[16] = {0}, a = h[0], b = h[1], c = h[2], e = h[3];
		for (int i = 0; i < 64; i++) {
			size_t q = o + i;
			u8 v = q < len ? m[q] : q == len ? 0x80 : q >= tot - 8 && q < tot - 4 ? (u8)((u32)len << 3 >> (8 * (q - tot + 8))) : 0;
			w[i / 4] |= (u32)v << (8 * (i % 4));
		}
		for (int i = 0; i < 64; i++) {
			u32 f; int g;
			if (i < 16) f = (b & c) | (~b & e), g = i;
			else if (i < 32) f = (e & b) | (~e & c), g = (5 * i + 1) % 16;
			else if (i < 48) f = b ^ c ^ e, g = (3 * i + 5) % 16;
			else f = c ^ (b | ~e), g = 7 * i % 16;
			f += a + K[i] + w[g];
			int s = S[i / 16 * 4 + i % 4];
			a = e; e = c; c = b; b += f << s | f >> (32 - s);
		}
		h[0] += a; h[1] += b; h[2] += c; h[3] += e;
	}
	for (int i = 0; i < 16; i++) d[i] = h[i / 4] >> (8 * (i % 4));
}
static u8 sb[256], ib[256], rk[176];
static u8 xt(u8 x) { return x << 1 ^ (x >> 7) * 0x1b; }
static u8 mul(u8 a, u8 b) { u8 r = 0; for (; b; b >>= 1, a = xt(a)) if (b & 1) r ^= a; return r; }
static void aes_key(const u8 *k) {
	if (!sb[0]) {
		u8 p = 1, q = 1;
		do {
			p = p ^ xt(p);
			q ^= q << 1; q ^= q << 2; q ^= q << 4; if (q & 128) q ^= 9;
			sb[p] = q ^ (u8)(q << 1 | q >> 7) ^ (u8)(q << 2 | q >> 6) ^ (u8)(q << 3 | q >> 5) ^ (u8)(q << 4 | q >> 4) ^ 0x63;
		} while (p != 1);
		sb[0] = 0x63;
		for (int i = 0; i < 256; i++) ib[sb[i]] = i;
	}
	memcpy(rk, k, 16);
	u8 rc = 1;
	for (int i = 16; i < 176; i += 4) {
		u8 t[4];
		memcpy(t, rk + i - 4, 4);
		if (i % 16 == 0) { u8 z = t[0]; t[0] = sb[t[1]] ^ rc; t[1] = sb[t[2]]; t[2] = sb[t[3]]; t[3] = sb[z]; rc = xt(rc); }
		for (int j = 0; j < 4; j++) rk[i + j] = rk[i + j - 16] ^ t[j];
	}
}
static void aes_block(u8 *s, int dec) {
	u8 t[16];
	#define ARK(r) for (int i = 0; i < 16; i++) s[i] ^= rk[(r) * 16 + i]
	if (!dec) {
		ARK(0);
		for (int r = 1; r <= 10; r++) {
			for (int i = 0; i < 16; i++) t[i] = sb[s[(i + 4 * (i % 4)) % 16]];
			for (int c = 0; c < 16; c += 4) for (int j = 0; j < 4; j++)
				s[c + j] = r == 10 ? t[c + j] : xt(t[c + j]) ^ xt(t[c + (j + 1) % 4]) ^ t[c + (j + 1) % 4] ^ t[c + (j + 2) % 4] ^ t[c + (j + 3) % 4];
			ARK(r);
		}
	} else {
		ARK(10);
		for (int r = 9; r >= 0; r--) {
			for (int i = 0; i < 16; i++) t[(i + 4 * (i % 4)) % 16] = ib[s[i]];
			memcpy(s, t, 16);
			ARK(r);
			if (r) for (int c = 0; c < 16; c += 4) {
				memcpy(t, s + c, 4);
				for (int j = 0; j < 4; j++) s[c + j] = mul(t[j], 14) ^ mul(t[(j + 1) % 4], 11) ^ mul(t[(j + 2) % 4], 13) ^ mul(t[(j + 3) % 4], 9);
			}
		}
	}
}

