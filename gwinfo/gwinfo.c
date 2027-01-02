/* gwinfo: lightweight web page for the Xiaomi mgl03 gateway. One thread; as a service a second process watches over it. Writes to flash when the user saves something, to the log, and the history once an hour. */
#define _GNU_SOURCE
#define VERSION "0.5.2" /* also add it to CHANGELOG.md */
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <linux/filter.h>
#include <net/if.h>
#include <netpacket/packet.h>
#include <net/ethernet.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/klog.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "names.h"
#include "page.h"
#include "vendors.h"

typedef uint8_t u8;
typedef uint32_t u32;
#include "crypto.h"
#include "monocypher.h"
static const char *ROOT = "", *IFACE = "wlan0";
static int MQPORT = 1883;

/* ---------- output ---------- */
static char out[49152];
static size_t on;
static void P(const char *f, ...) {
	va_list a;
	va_start(a, f);
	int n = vsnprintf(out + on, sizeof out - on, f, a);
	va_end(a);
	if (n > 0) on += (size_t)n < sizeof out - on ? (size_t)n : sizeof out - on - 1;
}
static void Jn(const char *s, size_t n) { /* JSON string */
	P("\"");
	for (size_t i = 0; i < n && on < sizeof out - 256; i++) {
		u8 c = s[i];
		if (c == '"' || c == '\\') P("\\%c", c);
		else if (c == '\n') P("\\n");
		else if (c < 32 || c == 127) P(" ");
		else if (c < 128) out[on++] = c;
		else { /* only valid UTF-8 may go out */
			int k = c >= 0xF0 && c < 0xF5 ? 3 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : 0, ok = k && i + k < n;
			for (int j = 1; ok && j <= k; j++) ok = ((u8)s[i + j] & 0xC0) == 0x80;
			if (!ok) { out[on++] = '?'; continue; }
			for (int j = 0; j <= k; j++) out[on++] = s[i + j];
			i += k;
		}
	}
	out[on] = 0;
	P("\"");
}
static void J(const char *s) { Jn(s, strlen(s)); }
static int first; /* no comma before the first list item */
static long now(void) { return time(0); }
static long ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }

static int rd(const char *p, char *b, int n) {
	char f[256];
	snprintf(f, sizeof f, "%s%s", ROOT, p);
	int fd = open(f, O_RDONLY | O_CLOEXEC | O_NONBLOCK), t = 0, r;
	if (fd < 0) { *b = 0; return -1; }
	while (t < n - 1 && (r = read(fd, b + t, n - 1 - t)) > 0) t += r;
	close(fd);
	b[t] = 0;
	return t;
}
static long field(const char *b, const char *k) {
	const char *p = strstr(b, k);
	return p ? atol(p + strlen(k)) : 0;
}
static char *name_of(const char *k) {
	static char r[64];
	char q[64];
	snprintf(q, sizeof q, "\n%s\t", k);
	const char *p = strstr(NAMES, q);
	if (!p) return 0;
	p += strlen(q);
	snprintf(r, sizeof r, "%.*s", (int)strcspn(p, "\n"), p);
	return r;
}
/* runs a fixed command with a timeout; user input never gets into it */
static int run(char *const av[], char *b, int n, int ms) {
	int p[2], t = 0;
	*b = 0;
	if (pipe(p)) return -1;
	pid_t c = fork();
	if (c < 0) { close(p[0]); close(p[1]); return -1; }
	if (!c) {
		sigset_t none;
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, 0);
		dup2(p[1], 1);
		int z = open("/dev/null", O_RDWR);
		dup2(z, 0); dup2(z, 2);
		for (int i = 3; i < 64; i++) close(i);
		execvp(av[0], av);
		_exit(127);
	}
	close(p[1]);
	struct pollfd f = {p[0], POLLIN, 0};
	while (t < n - 1 && poll(&f, 1, ms) > 0) {
		int r = read(p[0], b + t, n - 1 - t);
		if (r <= 0) break;
		t += r;
	}
	b[t] = 0;
	close(p[0]);
	kill(c, SIGKILL);
	waitpid(c, 0, 0);
	return t;
}

/* ---------- own files ---------- */
#define OWNDIR "/data/worgen-migatewaytools"
#include "service.h"
static long started;
static long ago(long t, long since) { /* s since something was heard at t; the time we have not been listening does not count, and neither does a corrected clock */
	long a = now() - t, m = mono() - since;
	return a < 0 ? 0 : a < m ? a : m;
}
static void keep(const char *p, const void *b, int n) { /* a snapshot in /tmp */
	char f[256], t[256];
	snprintf(f, sizeof f, "%s%s", ROOT, p);
	snprintf(t, sizeof t, "%s%s.new", ROOT, p);
	unlink(t);
	int o = open(t, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600), ok = o >= 0 && write(o, b, n) == n;
	if (o >= 0) close(o);
	if (!ok || rename(t, f)) unlink(t);
}
static int back(const char *p, void *b, int n) { /* 1: it is there and has the right size */
	char *t = malloc(n + 2);
	int ok = t && rd(p, t, n + 2) == n;
	if (ok) memcpy(b, t, n);
	free(t);
	return ok;
}
static int hx(const char *p) { /* two hex digits, or -1 */
	int v = 0;
	for (int i = 0; i < 2; i++) { int c = p[i] | 32; if (!isxdigit((u8)p[i])) return -1; v = v << 4 | (c > '9' ? c - 'a' + 10 : c - '0'); }
	return v;
}
static const char *word_to(const char *p, char *d, int n) { /* copies the next word of the line, returns what follows */
	p += strspn(p, " ");
	int k = strcspn(p, " \r\n");
	snprintf(d, n, "%.*s", k, p);
	return p + k;
}
static int rnd(void *b, int n) { /* 0: all bytes are random */
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC), r = fd >= 0 ? read(fd, b, n) : -1;
	if (fd >= 0) close(fd);
	return r != n;
}
static int stage(const char *p, const void *b, int n) { /* writes p.new; the old file is untouched */
	char t[256];
	snprintf(t, sizeof t, "%s" OWNDIR, ROOT);
	mkdir(t, 0700);
	snprintf(t, sizeof t, "%s%s.new", ROOT, p);
	unlink(t);
	int o = open(t, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600), ok = o >= 0 && write(o, b, n) == n && !fsync(o);
	if (o >= 0) close(o);
	if (!ok && o >= 0) unlink(t);
	return ok;
}
static int commit(const char *p) { /* the old one stays until the new one is complete */
	char f[256], t[256];
	snprintf(f, sizeof f, "%s%s", ROOT, p);
	snprintf(t, sizeof t, "%s%s.new", ROOT, p);
	if (rename(t, f)) { unlink(t); return 0; }
	snprintf(f, sizeof f, "%s" OWNDIR, ROOT);
	int d = open(f, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (d >= 0) { fsync(d); close(d); }
	return 1;
}

#include "history.h"

/* ---------- encryption ----------
 * A random data key encrypts the device list and its backups. The data key itself is kept in gwinfo.pass, locked with a key made
 * from the password. So the password is stored nowhere, a login is right if it opens the data key, and a new password only
 * locks the same data key again. Algorithms: Argon2id and XChaCha20-Poly1305 from Monocypher. */
#define PASS OWNDIR "/gwinfo.pass"
#define SEALED "$gwinfo1$"
enum { KB = 4096, ROUNDS = 3 }; /* memory (kB) and passes for new passwords; every file states its own */
static u8 dk[32]; /* the data key, in memory only */
static int unlocked;
static struct Seal { u32 kb, rounds; u8 b[88]; } seal; /* b: salt 16, nonce 24, mac 16, locked data key 32 */
static enum { FRESH, READY, BROKEN } vst; /* no password yet, there is one, the file cannot be used */
static const char *vwhy = "";

static const char *kdf(const char *pw, int n, const struct Seal *e, u8 key[32]) { /* slow on purpose; returns the problem or 0 */
	char m[1024];
	if (rd("/proc/meminfo", m, sizeof m) > 0 && field(m, "MemFree:") + field(m, "\nBuffers:") + field(m, "\nCached:") < (long)e->kb + 3072) return "The gateway has too little free memory right now. Try again a little later.";
	void *w = malloc(e->kb * 1024);
	if (!w) return "The gateway has too little free memory right now. Try again a little later.";
	int pr = getpriority(PRIO_PROCESS, 0);
	setpriority(PRIO_PROCESS, 0, 10); /* the stock programs come first */
	crypto_argon2(key, 32, w, (crypto_argon2_config){CRYPTO_ARGON2_ID, e->kb, e->rounds, 1}, (crypto_argon2_inputs){(const u8 *)pw, e->b, n, 16}, crypto_argon2_no_extras);
	setpriority(PRIO_PROCESS, 0, pr);
	free(w);
	return 0;
}
static int seal_ad(const struct Seal *e, u8 *a) { /* the settings are protected as well */
	char t[40];
	int n = snprintf(t, sizeof t, SEALED "%u$%u$", (unsigned)e->kb, (unsigned)e->rounds);
	memcpy(a, t, n); memcpy(a + n, e->b, 16);
	return n + 16;
}
static int seal_read(const char *p, struct Seal *e) { /* 1: fine */
	char *q;
	unsigned long k = strtoul(p + strlen(SEALED), &q, 10), r = *q == '$' ? strtoul(q + 1, &q, 10) : 0;
	if (*q++ != '$' || k < 8 || k > 16384 || !r || r > 20 || strspn(q, "0123456789abcdef") != 176) return 0;
	for (int i = 0; i < 88; i++) e->b[i] = hx(q + 2 * i);
	e->kb = k; e->rounds = r;
	return 1;
}
static int seal_open(const struct Seal *e, const u8 *key, u8 *to) { u8 a[64]; int n = seal_ad(e, a); return !crypto_aead_unlock(to, e->b + 40, key, e->b + 16, a, n, e->b + 56, 32); }
static const char *seal_make(const char *pw, int n) { /* locks dk with a password and replaces gwinfo.pass; returns the problem or 0 */
	struct Seal e = {KB, ROUNDS, {0}}, c;
	u8 key[32], a[64], t[32];
	char f[300];
	const char *r;
	if (rnd(e.b, 40)) return "There is no source of random numbers.";
	if ((r = kdf(pw, n, &e, key))) return r;
	int al = seal_ad(&e, a), k = snprintf(f, sizeof f, SEALED "%u$%u$", (unsigned)e.kb, (unsigned)e.rounds);
	crypto_aead_lock(e.b + 56, e.b + 40, key, e.b + 16, a, al, dk, 32);
	for (int i = 0; i < 88; i++) k += snprintf(f + k, sizeof f - k, "%02x", e.b[i]);
	f[k++] = '\n';
	r = "The password file cannot be written.";
	if (stage(PASS, f, k)) { /* does the new file really open the data key? only then may it replace the old one */
		rd(PASS ".new", f, sizeof f);
		if (seal_read(f, &c) && seal_open(&c, key, t) && !crypto_verify32(t, dk) && commit(PASS)) { seal = c; vst = READY; r = 0; }
	}
	crypto_wipe(key, 32); crypto_wipe(t, 32);
	return r;
}
static void lock(void);
static int new_sess(void);
static void dev_load(void);
static int lists(void);
static void vault(void) { /* looks at gwinfo.pass again; a password in plain text (older version, or a forgotten password) is locked away at once */
	char b[512];
	int n = rd(PASS, b, sizeof b);
	if (n < 0) {
		int gone = errno == ENOENT, l = lists();
		vst = gone && !l ? FRESH : BROKEN; /* with a device list this is no first start, so nobody may choose a password on the page */
		vwhy = gone ? "gwinfo.pass is missing, but there is a device list. Put gwinfo.pass back from a copy, or write a new password into it on the gateway." : "gwinfo.pass cannot be read.";
		return;
	}
	if (!strncmp(b, SEALED, strlen(SEALED))) {
		vst = seal_read(b, &seal) ? READY : BROKEN;
		vwhy = "gwinfo.pass is damaged. Put it back from a copy, or write a new password into it.";
		return;
	}
	int l = strcspn(b, "\r\n");
	vst = BROKEN;
	vwhy = "The password in gwinfo.pass has to be 8 to 126 characters long.";
	if (l >= 8 && l <= 126 && n < 200) {
		if (!unlocked && rnd(dk, 32)) vwhy = "There is no source of random numbers.";
		else {
			const char *r = seal_make(b, l);
			if (r) { vwhy = r; if (!unlocked) crypto_wipe(dk, 32); }
			else if (new_sess()) exit(1);
			else if (!unlocked) { unlocked = 1; dev_load(); }
		}
	}
	crypto_wipe(b, sizeof b);
}
static const char *check(const char *pw, int n) { /* opens the data key; returns the problem or 0 */
	u8 key[32], t[32];
	const char *r = kdf(pw, n, &seal, key);
	if (r) return r;
	int ok = seal_open(&seal, key, t);
	crypto_wipe(key, 32);
	if (!ok) return "Wrong password.";
	if (!unlocked || crypto_verify32(t, dk)) { lock(); memcpy(dk, t, 32); unlocked = 1; dev_load(); }
	crypto_wipe(t, 32);
	return 0;
}
/* ---------- internal message hub: the stock programs answer here ---------- */
enum { ME = 1 << 20, RULES = 16, APP = 32 }; /* addresses in miio_agent; ours is unused by the firmware. zigbee_gw (4) sends its replies to the cloud client, not to us */
static char ans[8192];
static const char *mierr;

static int hub(int to, const char *method, const char *params) { /* the JSON reply is in ans; 0: result, 1: error reply, -1: none */
	static u32 seq;
	char m[1200];
	struct sockaddr_un u = {.sun_family = AF_UNIX};
	snprintf(u.sun_path, sizeof u.sun_path, "%s/tmp/miio_agent.socket", ROOT);
	int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
	mierr = "the internal channel is unavailable";
	if (s < 0 || connect(s, (void *)&u, sizeof u)) { if (s >= 0) close(s); return -1; }
	u32 id = (now() % 100000) * 1000 + ++seq % 1000;
	int n = snprintf(m, sizeof m, "{\"method\":\"bind\",\"address\":%d}", ME); /* without this no reply arrives */
	int ok = send(s, m, n, MSG_NOSIGNAL) == n;
	n = snprintf(m, sizeof m, "{\"id\":%u,\"_to\":%d,\"method\":\"%s\",\"params\":%s}", id, to, method, params);
	if (n >= (int)sizeof m) { close(s); mierr = "request too long"; return -1; }
	ok = ok && send(s, m, n, MSG_NOSIGNAL) == n;
	mierr = "no response";
	long end = ms_now() + 2000, left;
	while (ok && (left = end - ms_now()) > 0) {
		struct pollfd f = {s, POLLIN, 0};
		if (poll(&f, 1, left) <= 0) break;
		n = recv(s, ans, sizeof ans - 1, 0);
		if (n <= 0) break;
		ans[n] = 0;
		if (strstr(ans, "\"method\":")) continue; /* a request or notification, not a reply */
		for (char *q = ans; (q = strstr(q, "\"id\":"));) if ((u32)strtoul(q += 5, 0, 10) == id) {
			close(s);
			mierr = 0;
			return strstr(ans, "\"error\":") && !strstr(ans, "\"result\":");
		}
	}
	close(s);
	return -1;
}
static const char *did(void) {
	static char d[32];
	char b[512], *p;
	if (!*d && rd("/data/miio/device.conf", b, sizeof b) > 0 && (p = strstr(b, "did=")))
		snprintf(d, sizeof d, "%.*s", (int)strspn(p + 4, "0123456789"), p + 4);
	return d;
}
/* masks secrets: values, lists and objects under keys like "token", "key", "psk", "pass", "pin"… */
static char *mask(char *v, int bs) { /* bs: number of \ before each delimiting quote (JSON embedded in a string) */
	int in = 0, depth = 0, n = 0;
	for (; *v; v++) {
		char c = *v;
		int q = c == '"' && n % (2 * (bs + 1)) == bs; /* a delimiter, not part of the text */
		n = c == '\\' ? n + 1 : 0;
		if (in) {
			if (!q) { *v = '*'; continue; }
			memset(v - bs, '\\', bs);
			in = 0;
			if (!depth) return v + 1;
		} else if (q) in = 1;
		else if (c == '"') return v; /* end of the outer string */
		else if (c == '[' || c == '{') depth++;
		else if (c == ']' || c == '}') { if (!depth) return v; if (!--depth) return v + 1; }
		else if (c == ',') { if (!depth) return v; }
		else if (c != ':' && c != '\\' && !isspace((u8)c)) *v = '*';
	}
	return v;
}
/* masks long key-like text whatever the field is called: 20+ hex digits, or (b64) 20+ characters mixing lower case, upper case and digits */
static void shape(char *s, int b64) {
	while (*s) {
		if (*s == '\\' && s[1] && s[strspn(s, "\\")] != '/') { s += 2; continue; }
		char *p = s;
		int hex = 1, up = 0, lo = 0, di = 0;
		for (;; p++) {
			u8 c = *p;
			if (isxdigit(c)) ;
			else if (b64 && (isalnum(c) || (c && strchr("+/=_-", c)) || (c == '\\' && p[strspn(p, "\\")] == '/'))) hex = 0;
			else break;
			up |= isupper(c); lo |= islower(c); di |= isdigit(c);
		}
		if (p - s >= 20 && (hex || (up && lo && di))) memset(s, '*', p - s);
		s = p > s ? p : s + 1;
	}
}
static const char *bad[] = {"token", "key", "ltmk", "ltk", "psk", "pass", "pwd", "secret", "pin", "setupcode", "random", 0};
static void redact(char *s) {
	for (char *p = s; (p = strchr(p, '"'));) {
		char *e = strchr(p + 1, '"');
		if (!e) break;
		char *v = e + 1 + strspn(e + 1, " \t\r\n");
		if (*v == ':') {
			int hit = 0, bs = 0;
			for (int i = 0; bad[i]; i++) for (char *q = p; q < e; q++) if (!strncasecmp(q, bad[i], strlen(bad[i]))) hit = 1;
			while (e[-1 - bs] == '\\') bs++;
			if (hit) { p = mask(v + 1, bs); continue; }
		}
		p = e; /* do not step in pairs: keys of JSON embedded in a string must be found too */
	}
	shape(s, 1);
}
static void redact_line(char *s) { /* plain-text log line: everything after a suspicious word is masked, as are 8+ hex byte pairs */
	for (char *p = s; *p; p++) for (int i = 0; bad[i]; i++) if (!strncasecmp(p, bad[i], strlen(bad[i])) && strncasecmp(p, "ping", 4)) {
		for (p += strlen(bad[i]); *p; p++) if ((u8)*p > 127 || isalnum((u8)*p)) *p = '*';
		goto pairs;
	}
pairs:
	for (char *p = s; *p;) {
		char *q = p;
		int k = 0;
		if (p == s || !isalnum((u8)p[-1])) while (isxdigit((u8)q[0]) && isxdigit((u8)q[1]) && !isalnum((u8)q[2])) { k++; q += 2; if (!*q || !strchr(" :-,", *q)) break; q++; }
		if (k >= 8) { for (; p < q; p++) if (isxdigit((u8)*p)) *p = '*'; }
		else p++;
	}
	shape(s, 1);
}

/* ---------- MQTT ---------- */
#define NE 40
static struct { long t; char k[40], v[200]; } ev[NE], sn[NE], sr[NE]; /* Zigbee events; MQTT messages, masked and original */
static u32 evn, snn;
static int mq = -1, mqst, sniff;
static long mqnext, mqping, sniffed;
static u8 mb[8192];
static int mbn, mqskip;

#define RAWT "gw/+/MessageReceived"
static void mq_close(void) { if (mq >= 0) close(mq); mq = -1; mqst = 0; mbn = mqskip = 0; mqnext = now() + 10; }
static void mq_send(const void *b, int n) { if (send(mq, b, n, MSG_NOSIGNAL) != n) mq_close(); }
static void mq_topic(int sub, const char *t) {
	u8 b[64];
	int n = strlen(t);
	b[0] = sub ? 0x82 : 0xA2; b[1] = 4 + n + sub; b[2] = 0; b[3] = 1; b[4] = 0; b[5] = n;
	memcpy(b + 6, t, n);
	b[6 + n] = 0;
	mq_send(b, 6 + n + sub);
}
static void mq_open(void) {
	mqnext = now() + 10;
	mq = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(MQPORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
	if (connect(mq, (void *)&a, sizeof a)) { mq_close(); return; }
	fcntl(mq, F_SETFL, O_NONBLOCK);
	mqping = now(); sniff = 0;
	mq_send("\x10\x12\0\4MQTT\4\2\0\x78\0\6gwinfo", 20);
}
static void add(typeof(ev[0]) *r, u32 *n, const char *k, int kn, const char *v, int vn) {
	typeof(ev[0]) *e = &r[(*n)++ % NE];
	e->t = now();
	snprintf(e->k, sizeof e->k, "%.*s", kn, k);
	snprintf(e->v, sizeof e->v, "%.*s", vn, v);
}
#define NL 24
static struct Lk { long t; int lqi, rssi, seq, mv, pc; u32 got, lost; char did[40], parent[24], model[33]; int heard, ncl; uint16_t cl[10]; } lk[NL]; /* what we know of each Zigbee device since startup */
#define ZBQUIET 10200 /* battery devices send something about every 55 minutes */
#define ZBFILE "/tmp/gwinfo.zb" /* survives a restart of the program, not of the gateway */
static int zbnew;
static long zbkept, mqsince;
static void zb_keep(void) { zbnew = 0; zbkept = mono(); keep(ZBFILE, lk, sizeof lk); }
static void zb_back(void) { /* battery, signal and when it was last heard; the counting starts again */
	if (!back(ZBFILE, lk, sizeof lk)) return;
	for (int i = 0; i < NL; i++) {
		struct Lk *l = &lk[i];
		if (!memchr(l->did, 0, sizeof l->did) || !*l->did || !memchr(l->parent, 0, sizeof l->parent) || !memchr(l->model, 0, sizeof l->model) || l->t <= 0 || l->t > now() + 60) { memset(l, 0, sizeof *l); continue; }
		l->seq = -1; l->got = l->lost = 0; l->heard = l->ncl = 0;
	}
}
static struct Lk *lk_get(const char *d, int dn) {
	int s = 0;
	if (dn < 1 || dn >= (int)sizeof lk[0].did) return 0;
	for (int i = 0; i < NL; i++) {
		if (!strncmp(lk[i].did, d, dn) && !lk[i].did[dn]) { s = i; goto found; }
		if (lk[i].t < lk[s].t) s = i; /* free or oldest slot */
	}
	memset(&lk[s], 0, sizeof lk[s]);
	lk[s].lqi = lk[s].seq = lk[s].pc = -1; /* mv, pc: battery in mV and in % as sent */
	memcpy(lk[s].did, d, dn);
found:
	lk[s].t = now();
	hist_heard(d, dn);
	zbnew = 1;
	return &lk[s];
}
static int cell(int mv, int pc) { int b = mv ? (mv - 2700) / 5 : pc; return mv && b < 0 ? 0 : b > 100 ? 100 : b; } /* battery in %: a button cell is empty at 2.7 V and full at 3.2 V. -1: unknown */
static void link_set(const char *d, int dn, int what, const char *v, int vn) { /* what: 7 = LQI, 36 = parent, 2008 and 2001 = battery */
	struct Lk *l = lk_get(d, dn);
	if (!l) return;
	int x = atoi(v);
	if (what == 7) l->lqi = x;
	else if (what == 2008) { if (x >= 1000 && x <= 5000) l->mv = x; }
	else if (what == 2001) { if (x > 0 && x <= 100) l->pc = x; }
	if (what > 2000 && cell(l->mv, l->pc) >= 0) hist_val(d, dn, H_BAT, cell(l->mv, l->pc));
	if (what == 36) { if (vn && *v == '"') v++, vn -= 2; snprintf(l->parent, sizeof l->parent, "%.*s", vn > 0 ? vn : 0, v); }
}
static unsigned hexat(const char *p, const char *k) { const char *q = strstr(p, k); return q ? strtoul(q + strlen(k), 0, 16) : 0xFFFF; }
/* gw/EUI/MessageReceived: each device numbers its own Zigbee messages 0-255, so a hole means messages that never arrived */
static void on_raw(const char *p) {
	const char *e = strstr(p, "\"eui64\":\"0x"), *a = strstr(p, "\"APSPlayload\":\"0x");
	char d[40] = "lumi.";
	int fc, seq, cmd;
	int n = 5;
	if (!e || !a) return;
	for (e += 11, e += strspn(e, "0"); isxdigit((u8)*e) && n < 21; e++) d[n++] = tolower((u8)*e);
	a += 17;
	struct Lk *l = lk_get(d, n);
	if (!l) return;
	l->heard = 1;
	if (!hexat(p, "\"profileId\":\"")) return; /* network management (joining and the like): different format, no numbering */
	unsigned c = hexat(p, "\"clusterId\":\"");
	int k = 0;
	while (k < l->ncl && l->cl[k] != c) k++;
	if (k == l->ncl && k < (int)(sizeof l->cl / sizeof *l->cl) && c < 0xFFFF) l->cl[l->ncl++] = c;
	if ((fc = hx(a)) < 0 || (int)strspn(a, "0123456789abcdefABCDEF") < (fc & 4 ? 10 : 6)) return;
	seq = hx(a + (fc & 4 ? 6 : 2)); cmd = hx(a + (fc & 4 ? 8 : 4)); /* a manufacturer code comes before the number */
	if (!c && !(fc & 7) && (cmd == 0x0A || cmd == 1)) { /* basic cluster, attribute 5: the device states its own model */
		const char *m = a + 6;
		int len, x;
		int ok = cmd == 1 ? !strncmp(m, "05000042", 8) : !strncmp(m, "050042", 6);
		m += cmd == 1 ? 8 : 6;
		if (ok && (len = hx(m)) > 0 && len < (int)sizeof l->model) {
			char t[33] = "";
			int i = 0;
			for (; i < len && (x = hx(m + 2 + 2 * i)) > 31 && x < 127; i++) t[i] = x;
			t[i] = 0;
			if (i == len) memcpy(l->model, t, sizeof t);
		}
	}
	if (!(fc & 3) && cmd != 0x0A && cmd != 0 && cmd != 2) return; /* answers repeat the number of the request, not their own */
	int gap = l->seq < 0 ? 1 : (int)((seq - l->seq) & 255);
	if (!gap || gap > 240) return; /* repeated or late message */
	if (gap <= 20) l->lost += gap - 1; /* a bigger jump is a restarted device */
	l->got++;
	l->seq = seq;
}
/* Zigbee chip data, asked the same way as zigbee_gw does: read on zigbee/recv, read_rsp on zigbee/send */
static const char *RN[] = {"8.0.2024", "8.0.2080", "8.0.2012", "8.0.2166"}; /* channel, version, transmit power, coordinator info */
static char rv[4][200];
static void mq_read_req(void) {
	static u32 seq;
	memset(rv, 0, sizeof rv);
	for (int i = 0; i < 4 && mq >= 0 && mqst; i++) {
		char b[256];
		int n = snprintf(b + 16, sizeof b - 16, "{\"cmd\":\"read\",\"did\":\"lumi.0\",\"id\":%u,\"params\":[{\"res_name\":\"%s\"}],\"source\":\"\",\"time\":%ld000}", 900000 + seq++ % 1000, RN[i], now());
		int l = n + 13, h = l > 127 ? 0 : 1; /* a length above 127 takes two bytes */
		if (n >= (int)sizeof b - 16) return;
		b[h] = 0x30;
		if (h) b[2] = l; else { b[1] = (l & 127) | 128; b[2] = l >> 7; }
		b[3] = 0; b[4] = 11;
		memcpy(b + 5, "zigbee/recv", 11);
		mq_send(b + h, 16 + n - h);
	}
}
static void on_read_rsp(const char *p) {
	for (int i = 0; i < 4; i++) {
		char q[32], t[1000];
		snprintf(q, sizeof q, "\"res_name\":\"%s\"", RN[i]);
		const char *m = strstr(p, q), *s = m, *v;
		if (!m) continue;
		while (s > p && *s != '{') s--;
		int d = 0, str = 0;
		size_t n = 0;
		for (; s[n] && n < sizeof t - 1; n++) { /* this result object only */
			char c = t[n] = s[n];
			if (c == '"' && s[n - (n > 0)] != '\\') str = !str;
			if (str) continue;
			if (c == '{' || c == '[') d++;
			else if ((c == '}' || c == ']') && !--d) break;
		}
		t[n] = 0; /* without the closing bracket */
		redact(t);
		if ((v = strstr(t, "\"value\":"))) {
			v += 8;
			n = *v == '"' ? strcspn(v + 1, "\"") + 2 : *v == '{' || *v == '[' ? strlen(v) : strcspn(v, ",");
			snprintf(rv[i], sizeof rv[i], "%.*s", (int)n, v);
		} else if ((v = strstr(t, "\"error_code\":"))) snprintf(rv[i], sizeof rv[i], "error %d", atoi(v + 13));
	}
}
static void on_msg(const char *t, int tn, char *p, int n) {
	char sv = p[n];
	p[n] = 0;
	if (tn > 19 && !memcmp(t, "gw/", 3) && !memcmp(t + tn - 16, "/MessageReceived", 16)) on_raw(p); /* before masking */
	if (sniff) {
		u32 i = snn;
		add(sr, &i, t, tn, p, n);
		redact(p);
		add(sn, &snn, t, tn, p, n);
		shape(sn[(snn - 1) % NE].k, 0);
	}
	if (tn == 11 && !memcmp(t, "zigbee/send", 11) && strstr(p, "\"cmd\":\"read_rsp\"")) on_read_rsp(p);
	char *d;
	int rep = strstr(p, "\"cmd\":\"report\"") != 0;
	if (tn == 11 && !memcmp(t, "zigbee/send", 11) && (rep || strstr(p, "\"cmd\":\"heartbeat\"")) && (d = strstr(p, "\"did\":\""))) {
		d += 7;
		int dn = strcspn(d, "\"");
		char *si = rep ? strstr(p, "\"rssi\":") : 0;
		struct Lk *l = si && atoi(si + 7) < 0 ? lk_get(d, dn) : 0;
		if (l) { l->rssi = atoi(si + 7); hist_val(d, dn, H_SIG, l->rssi); }
		for (char *r = p; (r = strstr(r, "\"res_name\":\""));) {
			r += 12;
			int rn = strcspn(r, "\"");
			char *v = strstr(r, "\"value\":"), txt[80];
			if (!v) break;
			v += 8;
			for (char *q = d; (q = strstr(q, "\"did\":\"")) && q < r;) { d = q += 7; dn = strcspn(d, "\""); } /* a heartbeat may list several devices */
			if (!strncmp(r, "8.0.2007\"", 9)) link_set(d, dn, 7, v, 0);
			if (!strncmp(r, "8.0.2036\"", 9)) link_set(d, dn, 36, v, strcspn(v, ",}"));
			if (!strncmp(r, "8.0.2008\"", 9)) link_set(d, dn, 2008, v, 0); /* mostly in the hourly heartbeat */
			if (!strncmp(r, "8.0.2001\"", 9)) link_set(d, dn, 2001, v, 0);
			if (!rep) continue;
			char *dot = memchr(r, '.', rn);
			int a = *r == '0' || atoi(r) ? atoi(r) : -1, b = dot ? atoi(dot + 1) : 0, x = atoi(v), i;
			if (rn > 5 && !strncmp(r + rn - 3, ".85", 3) && b > 0 && b < 100) {
				if (!a && b < 3) hist_val(d, dn, b == 1 ? H_TEMP : H_HUM, avg(x, 10));
				else if ((a == 13 || a == 3 || a == 4) && (i = hist_dev(d, dn, 1))) hist_add(i, a == 13 ? H_PRESS : a == 3 ? H_STATE : H_OUT, (a == 13 ? b - 1 : b) << 8 | (x & 255), 0);
			}
			snprintf(txt, sizeof txt, "%.*s=%.*s", rn < 24 ? rn : 24, r, (int)strcspn(v, ",}"), v);
			/* 13.x button, 3.x/4.x output, 0.x measurement, 8.0.2008/2001 battery */
			if (*r != '8' || !strncmp(r, "8.0.2008", 8) || !strncmp(r, "8.0.2001", 8)) add(ev, &evn, d, dn, txt, strlen(txt));
		}
	}
	p[n] = sv;
}
static void mq_read(void) {
	int r = recv(mq, mb + mbn, sizeof mb - 1 - mbn, 0);
	if (r <= 0) { if (r == 0 || (errno != EAGAIN && errno != EINTR)) mq_close(); return; }
	if (mqskip) { /* drop the rest of an oversized message */
		int d = r < mqskip ? r : mqskip;
		mqskip -= d;
		memmove(mb, mb + d, r -= d);
	}
	mbn += r;
	for (;;) {
		int l = 0, i = 1, sh = 0;
		for (;; i++, sh += 7) {
			if (i > 4) { mq_close(); return; }
			if (i >= mbn) return;
			l |= (mb[i] & 127) << sh;
			if (!(mb[i] & 128)) break;
		}
		i++;
		if (i + l > (int)sizeof mb - 1) { mqskip = i + l - mbn; mbn = 0; return; }
		if (i + l > mbn) return;
		u8 *b = mb + i;
		if (mb[0] >> 4 == 2) {
			if (l < 2 || b[1]) { mq_close(); return; }
			mqst = 1; mqsince = mono();
			mq_topic(1, "zigbee/send");
			if (mq >= 0) mq_topic(1, RAWT);
			if (mq < 0) return;
		} else if (mb[0] >> 4 == 3 && l >= 2) {
			int tn = b[0] << 8 | b[1], o = 2 + tn + (mb[0] & 6 ? 2 : 0);
			if (o <= l) on_msg((char *)b + 2, tn, (char *)b + o, l - o);
		}
		mbn -= i + l;
		memmove(mb, mb + i + l, mbn);
	}
}
static void mq_tick(void) {
	static long lost;
	static int said;
	long t = now();
	if (mqst) { if (said) { note("MQTT is back"); hist_add(0, H_MQON, 0, 0); } lost = said = 0; }
	else if (!lost) lost = mono() + 1;
	else if (!said && mono() - lost > 120) { said = 1; hist_add(0, H_MQOFF, 0, lost); note("no MQTT connection for two minutes, so no button presses arrive"); }
	if (mq < 0) { if (t >= mqnext) mq_open(); return; }
	if (t - mqping >= 50) { mqping = t; mq_send("\xC0\0", 2); if (mq < 0) return; }
	int want = t - sniffed < 15;
	if (mqst && want != sniff) { /* raw sniffing only runs while someone is watching */
		sniff = want;
		static const char *part[] = {"zigbee/send", RAWT};
		if (want) mq_topic(1, "#");
		for (int k = 0; k < 2 && mq >= 0; k++) mq_topic(!want, part[k]);
		if (!want && mq >= 0) mq_topic(0, "#"); /* the new subscription always comes first, so nothing is missed */
	}
}

/* ---------- SQLite reader: returns only the requested, non-secret columns ---------- */
typedef struct { int type; long num; const u8 *s; int len; } Col;
static int dbf = -1, pgs;
static int be(const u8 *p, int n) { int v = 0; while (n--) v = v << 8 | *p++; return v; }
static const u8 *vi(const u8 *p, const u8 *e, long long *v) {
	*v = 0;
	for (int i = 0; i < 9 && p < e; i++) { *v = *v << 7 | (*p & 127); if (!(*p++ & 128)) break; }
	return p;
}
static void walk(int pg, int depth, void (*cb)(Col *, int, void *), void *u) {
	u8 *b;
	if (depth > 6 || pg < 1 || on > sizeof out - 2048 || !(b = malloc(pgs))) return;
	if (pread(dbf, b, pgs, (off_t)(pg - 1) * pgs) == pgs) {
		u8 *h = b + (pg == 1 ? 100 : 0);
		int n = be(h + 3, 2), in = h[0] == 5;
		if ((in || h[0] == 13) && h - b + (in ? 12 : 8) + 2 * n <= pgs) for (int i = 0; i < n; i++) {
			int o = be(h + (in ? 12 : 8) + 2 * i, 2);
			if (o + 4 > pgs) continue;
			if (in) { walk(be(b + o, 4), depth + 1, cb, u); continue; }
			long long pl, x;
			const u8 *p = vi(b + o, b + pgs, &pl), *e = b + pgs;
			p = vi(p, e, &x);
			int X = pgs - 35, M = (pgs - 12) * 32 / 255 - 23;
			long long loc = pl;
			if (pl > X) { loc = M + (pl - M) % (pgs - 4); if (loc > X) loc = M; }
			if (loc < 1 || p + loc > e) continue;
			e = p + loc;
			const u8 *q = vi(p, e, &x), *hd = p + x;
			if (x < 1 || hd > e) continue;
			Col c[8];
			int k = 0;
			const u8 *d = hd;
			while (q < hd && k < 8) {
				long long t;
				q = vi(q, hd, &t);
				static const u8 L[] = {0,1,2,3,4,6,8,8,0,0,0,0};
				long long len = t < 12 ? L[t < 0 ? 0 : t] : (t - 12) / 2;
				if (d + len > e || len < 0) break;
				c[k].type = t; c[k].s = d; c[k].len = len;
				c[k].num = t == 9 ? 1 : t >= 1 && t <= 4 ? be(d, len) : 0;
				d += len;
				k++;
			}
			cb(c, k, u);
		}
		if (in) walk(be(h + 8, 4), depth + 1, cb, u);
	}
	free(b);
}
struct F { const char *n; int root; };
static void find_cb(Col *c, int k, void *u) {
	struct F *f = u;
	if (k >= 4 && c[0].len == 5 && !memcmp(c[0].s, "table", 5) && c[1].len == (int)strlen(f->n) && !memcmp(c[1].s, f->n, c[1].len)) f->root = c[3].num;
}
static void ble_cb(Col *c, int k, void *u) {
	if (k < 3 || c[1].len != 12) return;
	char m[18], pd[12];
	int mesh = u != 0;
	const char *s = (const char *)c[1].s;
	for (int i = 0; i < 6; i++) { /* the MAC is byte-reversed in the normal table */
		int q = mesh ? i : 5 - i;
		m[i * 3] = s[q * 2]; m[i * 3 + 1] = s[q * 2 + 1]; m[i * 3 + 2] = i < 5 ? ':' : 0;
	}
	snprintf(pd, sizeof pd, "%ld", c[2].num);
	char *nm = name_of(pd);
	P("%s{\"mac\":", first++ ? "," : ""); J(m);
	P(",\"did\":\""); if (!mesh && k > 4 && c[4].len < 24) for (int i = 0; i < c[4].len; i++) if (isalnum(c[4].s[i]) || c[4].s[i] == '.') P("%c", c[4].s[i]);
	P("\",\"pid\":%s,\"mesh\":%d,\"name\":", pd, mesh); J(nm ? nm : ""); P("}");
}
static void api_ble(void) {
	char f[256];
	u8 h[100];
	snprintf(f, sizeof f, "%s/data/miio/mible_local.db", ROOT);
	P("{\"devs\":[");
	first = 0;
	int ok = 0;
	dbf = open(f, O_RDONLY | O_CLOEXEC);
	if (dbf >= 0 && pread(dbf, h, 100, 0) == 100 && !memcmp(h, "SQLite format 3", 16)) {
		pgs = be(h + 16, 2);
		if (pgs == 1) pgs = 65536;
		if (pgs >= 512) {
			ok = 1;
			struct F a = {"gateway_authed_table", 0}, m = {"mesh_device_v3", 0};
			walk(1, 0, find_cb, &a); walk(1, 0, find_cb, &m);
			if (a.root) walk(a.root, 0, ble_cb, 0);
			if (m.root) walk(m.root, 0, ble_cb, (void *)1);
		}
	}
	if (dbf >= 0) close(dbf);
	P("],\"ok\":%d}", ok);
}

/* ---------- API ---------- */
static int raw; /* the page asked for secrets too; the masked version is still sent, the report is built from that */
static void api_live(int since) {
	u32 s = evn > NE ? evn - NE : 0;
	if ((u32)since > s && (u32)since <= evn) s = since;
	P("{\"now\":%ld,\"mqtt\":%d,\"n\":%u,\"ev\":[", now(), mqst, evn);
	for (u32 i = s; i < evn; i++) { P("%s[%ld,", i > s ? "," : "", ev[i % NE].t); J(ev[i % NE].k); P(","); J(ev[i % NE].v); P("]"); }
	P("]}");
}
static void api_sniff(void) {
	sniffed = now();
	mq_tick();
	P("{\"on\":%d,\"m\":[", sniff);
	for (u32 i = snn > NE ? snn - NE : 0, f = i; i < snn; i++) { P("%s[%ld,", i > f ? "," : "", sn[i % NE].t); J(sn[i % NE].k); P(","); J(sn[i % NE].v); P("]"); }
	if (raw) {
		P("],\"t\":[");
		for (u32 i = snn > NE ? snn - NE : 0, f = i; i < snn; i++) { P("%s[%ld,", i > f ? "," : "", sr[i % NE].t); J(sr[i % NE].k); P(","); J(sr[i % NE].v); P("]"); }
	}
	P("]}");
}
static void kv(const char *b, const char *k, const char *as) { /* from a key=value line */
	char q[40];
	snprintf(q, sizeof q, "\n%s=", k);
	const char *p = !strncmp(b, q + 1, strlen(q) - 1) ? b - 1 : strstr(b, q);
	P(",\"%s\":", as);
	if (p) { p += strlen(q); Jn(p, strcspn(p, "\r\n")); } else P("\"\"");
}
static void api_sys(void) {
	char b[4096];
	struct statvfs v;
	char f[128];
	rd("/proc/uptime", b, sizeof b);
	P("{\"ver\":\"" VERSION "\",\"up\":%ld,\"svc\":%d,\"run\":%ld,\"rest\":%u,\"last\":", atol(b), svc, mono() - started, (unsigned)sh->rest); J(sh->last);
	rd("/proc/loadavg", b, sizeof b); b[strcspn(b, " \n")] = 0; P(",\"load\":"); J(b);
	rd("/proc/meminfo", b, sizeof b);
	long av = field(b, "MemAvailable:");
	if (!av) av = field(b, "MemFree:") + field(b, "Buffers:") + field(b, "\nCached:");
	P(",\"mem\":%ld,\"avail\":%ld", field(b, "MemTotal:"), av);
	snprintf(f, sizeof f, "%s/data", ROOT);
	if (!statvfs(f, &v)) P(",\"disk\":%lu,\"free\":%lu", (unsigned long)((uint64_t)v.f_blocks * v.f_frsize / 1024), (unsigned long)((uint64_t)v.f_bavail * v.f_frsize / 1024));
	rd("/etc/rootfs_fw_info", b, sizeof b); kv(b, "version", "fw"); kv(b, "mod", "mod");
	rd("/data/miio/device.country", b, sizeof b); b[strcspn(b, "\r\n")] = 0; P(",\"region\":"); J(b);
	rd("/proc/version", b, sizeof b); b[strcspn(b, "(")] = 0; P(",\"kernel\":"); J(b);
	rd("/data/miio/device.conf", b, sizeof b); kv(b, "model", "model"); /* only this line goes out, the key does not */
	snprintf(f, sizeof f, "%s/dev/buzzer", ROOT); P(",\"buzzer\":%d", access(f, F_OK) == 0);
	static const int pin[] = {57, 56, 54}; /* red, green, blue */
	int led = 0;
	for (int i = 0; i < 3; i++) { snprintf(f, sizeof f, "/sys/class/gpio/gpio%d/value", pin[i]); rd(f, b, 8); if (*b == '1') led |= 1 << i; else if (!*b) led = -8; }
	P(",\"led\":%d", led < 0 ? -1 : led);
	rd("/proc/tty/driver/serial", b, sizeof b); P(",\"uart\":"); J(b); /* byte and error counters */
	rd("/proc/self/statm", b, sizeof b); char *r = strchr(b, ' '); P(",\"self\":%ld}", r ? atol(r) * (sysconf(_SC_PAGESIZE) / 1024) : 0);
}
static void api_wifi(void) {
	char b[2048];
	char *a[] = {"wpa_cli", "-i", (char *)IFACE, "status", 0}, *s[] = {"wpa_cli", "-i", (char *)IFACE, "signal_poll", 0};
	run(a, b, sizeof b, 1500);
	P("{\"x\":0"); kv(b, "ssid", "ssid"); kv(b, "wpa_state", "state"); kv(b, "ip_address", "ip"); kv(b, "freq", "freq");
	kv(b, "key_mgmt", "sec"); kv(b, "group_cipher", "group");
	run(s, b, sizeof b, 1500);
	kv(b, "RSSI", "rssi"); kv(b, "LINKSPEED", "speed"); P("}");
}
static void api_procs(void) {
	static const char *want[] = {"mosquitto", "miio_agent", "miio_client", "basic_gw", "basic_app", "Lumi_Z3GatewayH", "zigbee_agent", "zigbee_gw", "silabs_ncp_bt", "mijia_automatio", "homekitserver", "central_lite", 0};
	int seen[16] = {0};
	char f[64], b[256];
	snprintf(f, sizeof f, "%s/proc", ROOT);
	DIR *d = opendir(f);
	struct dirent *e;
	P("{\"p\":[");
	int n = 0;
	while (d && (e = readdir(d))) {
		if (!isdigit((u8)e->d_name[0])) continue;
		snprintf(f, sizeof f, "/proc/%.12s/statm", e->d_name);
		if (rd(f, b, sizeof b) < 1) continue;
		char *r = strchr(b, ' ');
		long kb = r ? atol(r) * (sysconf(_SC_PAGESIZE) / 1024) : 0;
		if (!kb) continue; /* kernel thread */
		snprintf(f, sizeof f, "/proc/%.12s/comm", e->d_name);
		rd(f, b, sizeof b); b[strcspn(b, "\n")] = 0;
		for (int i = 0; want[i]; i++) if (!strcmp(b, want[i])) seen[i] = 1;
		P("%s[", n++ ? "," : ""); J(b); P(",%ld]", kb);
	}
	if (d) closedir(d);
	P("],\"missing\":[");
	n = 0;
	for (int i = 0; want[i]; i++) if (!seen[i]) { P("%s", n++ ? "," : ""); J(want[i]); }
	P("]}");
}
static void api_zb(void) {
	char *b = malloc(65536);
	P("[");
	int n = 0;
	if (b && rd("/data/zigbee/device.info", b, 65536) > 0) for (char *p = b; (p = strstr(p, "\"model\":\""));) {
		char m[64], di[64] = "";
		snprintf(m, sizeof m, "%.*s", (int)strcspn(p + 9, "\""), p + 9);
		char *s = p, *e = p; /* object boundaries */
		while (s > b && *s != '{') s--;
		e += strcspn(e, "}");
		char *q = strstr(s, "\"did\":\"");
		if (q && q < e) snprintf(di, sizeof di, "%.*s", (int)strcspn(q + 7, "\""), q + 7);
		char *nm = name_of(m);
		P("%s{\"did\":", n++ ? "," : ""); J(di); P(",\"model\":"); J(m); P(",\"name\":"); J(nm ? nm : ""); P("}");
		p = e;
	}
	free(b);
	P("]");
}
static void emit(int r) { /* print the reply of a stock program */
	P("{\"ok\":%d", r == 0);
	if (raw && r >= 0) { P(",\"t\":"); J(ans); }
	P(",\"r\":");
	if (r < 0) J(mierr ? mierr : "no reply");
	else { redact(ans); J(ans); }
	P("}");
}
static void api_ctl(void) {
	char p[1000];
	int n = snprintf(p, sizeof p, "[{\"did\":\"%s\",\"siid\":6,\"piid\":6}", did());
	static const int pi[] = {1, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 22}; /* mode, 4 x (delay, duration, volume), alarm sounding */
	for (int i = 0; i < 14; i++) n += snprintf(p + n, sizeof p - n, ",{\"did\":\"%s\",\"siid\":3,\"piid\":%d}", did(), pi[i]);
	snprintf(p + n, sizeof p - n, "]");
	emit(hub(APP, "get_properties", p));
}
static void api_probe(int si) { /* which properties exist? read-only */
	P("[");
	for (int c = 0; c < 3; c++) {
		char p[900];
		int n = 0;
		for (int i = 1; i <= 10; i++) n += snprintf(p + n, sizeof p - n, "%s{\"did\":\"%s\",\"siid\":%d,\"piid\":%d}", i > 1 ? "," : "[", did(), si, c * 10 + i);
		snprintf(p + n, sizeof p - n, "]");
		int r = hub(APP, "get_properties", p);
		P("%s", c ? "," : "");
		emit(r);
		if (r < 0) break;
	}
	P("]");
}
/* query messages only; the page cannot send anything else. Each goes to the program that registered it. */
static const struct { int to; const char *m, *p; } Q[] = {
	{RULES, "miIO.get_time_info", "[]"}, {RULES, "miIO.get_mijia_local_auto_ver", "[]"},
	/* the gateway keeps its own list of Wi-Fi devices it can control; the right parameters are unknown, so the read is tried in several forms */
	{RULES, "miIO.get_all_lan_devices", "{}"}, {RULES, "miIO.get_all_lan_devices", "{\"device_list\":[]}"}, {RULES, "miIO.get_all_lan_devices", "\"\""},
	{RULES, "miIO.get_all_rules", "{}"}, {RULES, "miIO.get_all_rules", "\"\""}};
enum { NQ = sizeof Q / sizeof *Q };
static void api_methods(void) { P("["); for (int i = 0; i < NQ; i++) { P("%s", i ? "," : ""); { char t[80]; snprintf(t, sizeof t, "%s%s%s", Q[i].m, i < 2 ? "" : " ", i < 2 ? "" : Q[i].p); J(t); } } P("]"); }

static void api_radio(int ask) { /* v=1 sends the read requests; the answers arrive later over MQTT */
	if (ask == 1) mq_read_req();
	P("{\"mqtt\":%d,\"v\":[", mqst);
	for (int i = 0; i < 4; i++) { P("%s", i ? "," : ""); J(rv[i]); }
	P("]}");
}
static void api_link(void) {
	P("{\"now\":%ld,\"mqtt\":%d,\"up\":%ld,\"l\":[", now(), mqst, mqst ? mono() - mqsince : 0);
	for (int i = 0, n = 0; i < NL; i++) if (lk[i].t) { P("%s{\"did\":", n++ ? "," : ""); J(lk[i].did); P(",\"lqi\":%d,\"rssi\":%d,\"got\":%u,\"lost\":%u,\"parent\":", lk[i].lqi, lk[i].rssi, lk[i].got, lk[i].lost); J(lk[i].parent); P(",\"t\":%ld,\"ago\":%ld,\"heard\":%d,\"model\":", lk[i].t, mqst ? ago(lk[i].t, mqsince) : 0, lk[i].heard); J(lk[i].model);
		int b = cell(lk[i].mv, lk[i].pc);
		if (b >= 0) P(",\"bat\":%d", b);
		if (lk[i].mv) P(",\"mv\":%d", lk[i].mv);
		P(",\"cl\":["); for (int k = 0; k < lk[i].ncl; k++) P("%s\"%04x\"", k ? "," : "", lk[i].cl[k]); P("]}"); }
	P("]}");
}
/* connection-related lines of the kernel log (v=0) or the miio_client log (v=1), at most the last 10 kB */
static void api_log(int which) {
	enum { SZ = 65536, MAX = 10000 };
	static const char *w[] = {"wlan", "assoc", "auth", "wifi", "offline", "online", "disconnect", "reconnect", "rssi", "bssid", "gateway", "getway", 0};
	char *b = malloc(SZ), *o = malloc(MAX + 1);
	int n = -1, all = 0, hit = 0, at = MAX;
	if (b && o) {
		if (which == 0 && !*ROOT) n = klogctl(3, b, SZ - 1); /* 3: read all, does not clear */
		else {
			char f[256];
			snprintf(f, sizeof f, "%s%s", ROOT, which ? "/var/log/miio_client.log" : "/kmsg");
			int fd = open(f, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
			if (fd >= 0) {
				off_t e = lseek(fd, 0, SEEK_END);
				n = pread(fd, b, SZ - 1, e > SZ - 1 ? e - (SZ - 1) : 0);
				close(fd);
			}
		}
	}
	P("{\"ok\":%d", n >= 0);
	if (n >= 0) {
		for (int i = 0; i < n; i++) if (!b[i]) b[i] = ' ';
		b[n] = 0;
		o[MAX] = 0;
		int full = 0;
		for (int e = n; e > 0;) { /* backwards, line by line */
			int z = e;
			if (b[z - 1] == '\n') z--;
			int s = z;
			while (s > 0 && b[s - 1] != '\n') s--;
			if (s == 0 && n == SZ - 1) break; /* cut-off first line: a secret's name may be missing */
			b[z] = 0;
			all++;
			int ok = 0;
			for (int i = 0; w[i] && !ok; i++) ok = strcasestr(b + s, w[i]) != 0;
			if (ok && !full) {
				if (z - s + 1 > at) full = 1;
				else { hit++; at -= z - s + 1; memcpy(o + at, b + s, z - s); o[at + z - s] = '\n'; }
			}
			e = s;
		}
		if (raw) { P(",\"t\":"); J(o + at); }
		for (char *l = o + at; *l;) { char *e = strchr(l, '\n'); *e = 0; redact_line(l); *e = '\n'; l = e + 1; }
		P(",\"all\":%d,\"hit\":%d,\"r\":", all, hit); J(o + at);
	}
	P("}");
	free(b); free(o);
}
static void lsdir(const char *key, const char *dir) {
	char f[128];
	snprintf(f, sizeof f, "%s%s", ROOT, dir);
	DIR *d = opendir(f);
	struct dirent *e;
	int n = 0;
	P("\"%s\":[", key);
	while (d && (e = readdir(d)) && on < sizeof out - 4096) if (e->d_name[0] != '.') { P("%s", n++ ? "," : ""); J(e->d_name); }
	if (d) closedir(d);
	P("],");
}
static void api_hw(void) { /* hardware and system inventory */
	char f[300], b[3000], a[300];
	P("{");
	lsdir("dev", "/dev"); lsdir("bin", "/bin"); lsdir("net", "/sys/class/net"); lsdir("cls", "/sys/class");
	P("\"gpio\":[");
	snprintf(f, sizeof f, "%s/sys/class/gpio", ROOT);
	DIR *d = opendir(f);
	struct dirent *e;
	int n = 0;
	while (d && (e = readdir(d))) if (!strncmp(e->d_name, "gpio", 4) && isdigit((u8)e->d_name[4])) {
		snprintf(f, sizeof f, "/sys/class/gpio/%.20s/direction", e->d_name); rd(f, a, 20); a[strcspn(a, "\n")] = 0;
		snprintf(f, sizeof f, "/sys/class/gpio/%.20s/value", e->d_name); rd(f, b, 20); b[strcspn(b, "\n")] = 0;
		P("%s[", n++ ? "," : ""); J(e->d_name); P(","); J(a); P(","); J(b); P("]");
	}
	if (d) closedir(d);
	P("]");
	static const char *t[] = {"mtd", "/proc/mtd", "cpu", "/proc/cpuinfo", "irq", "/proc/interrupts", "input", "/proc/bus/input/devices", "fs", "/proc/filesystems", "drv", "/proc/devices", 0};
	for (int i = 0; t[i]; i += 2) { rd(t[i + 1], b, sizeof b); P(",\"%s\":", t[i]); J(b); }
	P("}");
}

/* what the kernel has really found: no guessing, only links and attributes the kernel itself maintains */
static const char *base(const char *p) { /* last part of a link's target, or "" */
	static char b[256];
	char f[300];
	snprintf(f, sizeof f, "%s%s", ROOT, p);
	int n = readlink(f, b, sizeof b - 1);
	b[n > 0 ? n : 0] = 0;
	char *s = strrchr(b, '/');
	return s ? s + 1 : b;
}
static void subdirs(const char *dir, int depth, void (*cb)(const char *, const char *, const char *)) { /* cb(path, group, name) for /dir/group[/devices]/name */
	char f[300], g[200];
	snprintf(f, sizeof f, "%s%s", ROOT, dir);
	DIR *d = opendir(f), *k;
	struct dirent *e, *x;
	while (d && (e = readdir(d))) {
		if (*e->d_name == '.' || snprintf(g, sizeof g, "%s/%.60s%s", dir, e->d_name, depth ? "/devices" : "") >= (int)sizeof g) continue;
		snprintf(f, sizeof f, "%s%s", ROOT, g);
		if (!(k = opendir(f))) continue;
		while ((x = readdir(k)) && on < sizeof out - 16384) if (*x->d_name != '.') {
			snprintf(f, sizeof f, "%s/%.90s", g, x->d_name);
			cb(f, e->d_name, x->d_name);
		}
		closedir(k);
	}
	if (d) closedir(d);
}
static void bus_cb(const char *p, const char *bus, const char *name) {
	static const char *at[] = {"product", "model", "name", "modalias", "type", 0};
	char f[340], b[120] = "";
	for (int i = 0; at[i] && !*b; i++) { snprintf(f, sizeof f, "%s/%s", p, at[i]); rd(f, b, sizeof b); b[strcspn(b, "\n")] = 0; }
	snprintf(f, sizeof f, "%s/driver", p);
	P("%s[", first++ ? "," : ""); J(bus); P(","); J(name); P(","); J(base(f)); P(","); J(b); P("]");
}
static void cls_cb(const char *p, const char *cls, const char *name) {
	char f[340], hw[100];
	snprintf(f, sizeof f, "%s/device", p);
	snprintf(hw, sizeof hw, "%.99s", base(f));
	if (!*hw) return; /* purely software device */
	snprintf(f, sizeof f, "%s/device/driver", p);
	P("%s[", first++ ? "," : ""); J(cls); P(","); J(name); P(","); J(hw); P(","); J(base(f)); P("]");
}
static void api_walk(void) {
	char f[300], b[3000];
	struct dirent *e, *x;
	P("{\"bus\":["); first = 0; subdirs("/sys/bus", 1, bus_cb);
	P("],\"cls\":["); first = 0; subdirs("/sys/class", 0, cls_cb);
	P("],\"chips\":[");
	first = 0;
	snprintf(f, sizeof f, "%s/sys/class/gpio", ROOT);
	DIR *d = opendir(f), *k;
	while (d && (e = readdir(d))) if (!strncmp(e->d_name, "gpiochip", 8)) {
		static const char *at[] = {"label", "base", "ngpio"};
		P("%s[", first++ ? "," : ""); J(e->d_name);
		for (int i = 0; i < 3; i++) { snprintf(f, sizeof f, "/sys/class/gpio/%.30s/%s", e->d_name, at[i]); rd(f, b, 60); b[strcspn(b, "\n")] = 0; P(","); J(b); }
		P("]");
	}
	if (d) closedir(d);
	P("],\"use\":["); /* which program holds which device open */
	first = 0;
	snprintf(f, sizeof f, "%s/proc", ROOT);
	d = opendir(f);
	while (d && (e = readdir(d))) if (isdigit((u8)*e->d_name)) {
		char seen[600] = " ";
		snprintf(f, sizeof f, "%s/proc/%.12s/fd", ROOT, e->d_name);
		if (!(k = opendir(f))) continue;
		while ((x = readdir(k)) && on < sizeof out - 14000) {
			char t[80], q[90];
			snprintf(f, sizeof f, "%s/proc/%.12s/fd/%.12s", ROOT, e->d_name, x->d_name);
			int n = readlink(f, t, sizeof t - 1);
			t[n > 0 ? n : 0] = 0;
			if (strncmp(t, "/dev/", 5) || strstr("null zero console tty random urandom ptmx log ", t + 5) || !strncmp(t, "/dev/pts", 8)) continue;
			snprintf(q, sizeof q, " %s ", t + 5);
			if (strstr(seen, q) || strlen(seen) + strlen(q) >= sizeof seen) continue;
			strcat(seen, q + 1);
			snprintf(f, sizeof f, "/proc/%.12s/comm", e->d_name); rd(f, b, 40); b[strcspn(b, "\n")] = 0;
			P("%s[", first++ ? "," : ""); J(b); P(","); J(t + 5); P("]");
		}
		closedir(k);
	}
	if (d) closedir(d);
	P("]");
	static const char *t[] = {"uart", "/proc/tty/driver/serial", "mem", "/proc/iomem", "part", "/proc/partitions", 0};
	for (int i = 0; t[i]; i += 2) { rd(t[i + 1], b, sizeof b); P(",\"%s\":", t[i]); J(b); }
	P("}");
}

/* ---------- Wi-Fi devices: lamps and plugs, controlled over their local miIO protocol ---------- */
#define DEVS OWNDIR "/gwinfo.devices"
static int MIPORT = 54321;
static const u8 HELLO[32] = {0x21,0x31,0,0x20,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255}; /* miIO greeting, answered without the token */
enum { ON, BR, CT, RGB, MODE, WATT, FAULT, NP };
static const char *PN[NP] = {"on", "br", "ct", "rgb", "mode", "w", "fault"};
static const struct { const char *m; int plug, ct0, ct1; u8 pr[NP][2]; } MD[] = { /* siid and piid of each property, from miot-spec.org */
	{"yeelink.light.color5", 0, 1700, 6500, {{2,1},{2,2},{2,3},{2,4},{2,5}}},
	{"yeelink.light.ceiling22", 0, 2600, 6100, {{2,1},{2,2},{2,3},{0,0},{2,4}}},
	{"cuco.plug.v2eur", 1, 0, 0, {{2,1},{0,0},{0,0},{0,0},{0,0},{11,2},{2,3}}}};
enum { ND = 128, LISTMAX = 65536, BAKS = 5 }; /* most devices, most bytes of a list, backups kept */
static struct Dev { char name[64], id[24], model[40]; struct in_addr ip; u8 tk[16]; int has, md, via; long dead; const char *why; } dv[ND]; /* via: 0 unknown, 1 numbered properties, 2 older Yeelight commands */
static int ndv, dbad; /* dbad: there is a list but it cannot be opened */

static int word(const char *v, size_t max) { size_t n = strlen(v); return n && n < max && strspn(v, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == n; }
static void dev_model(struct Dev *d) {
	d->md = -1;
	for (int i = 0; i < (int)(sizeof MD / sizeof *MD); i++) if (!strcmp(d->model, MD[i].m)) d->md = i;
	if (!strncmp(d->model, "lumi.gateway.", 13)) { d->has = 0; memset(d->tk, 0, 16); } /* the gateway's own token is not needed */
}
/* "NAME: … ID: … IP: … TOKEN: … MODEL: …" lines, as Xiaomi Cloud Tokens Extractor writes them. Anything else is ignored, Bluetooth keys and tokens too.
 * Returns the number of devices or -1 if there are more than ND; bad: blocks without a usable ID. Changes b. */
static int dev_parse(char *b, struct Dev *l, int *bad) {
	int n = 0, in = 0;
	*bad = 0;
	for (char *e; ; b = e) {
		int last = !*b;
		e = b + strcspn(b, "\n");
		if (*e) *e++ = 0;
		b += strspn(b, " \t");
		char *v = strchr(b, ':');
		if (v) {
			*v++ = 0;
			v += strspn(v, " \t");
			for (int k = strlen(v); k && isspace((u8)v[k - 1]);) v[--k] = 0;
		}
		if (last || (v && !strcmp(b, "NAME"))) {
			if (in) { if (*l[n].id) { dev_model(&l[n]); n++; } else { crypto_wipe(&l[n], sizeof *l); ++*bad; } }
			if (last) return n;
			if (n == ND) return -1;
			in = 1;
			memset(&l[n], 0, sizeof *l);
			int k = snprintf(l[n].name, sizeof l[n].name, "%s", v);
			if (k >= (int)sizeof l[n].name) { /* do not cut a letter in half */
				k = sizeof l[n].name - 1;
				if ((v[k] & 0xC0) == 0x80) { while (k && (v[k] & 0xC0) == 0x80) k--; l[n].name[k] = 0; }
			}
			continue;
		}
		if (!in || !v) continue;
		struct Dev *d = &l[n];
		if (!strcmp(b, "ID")) { if (word(v, sizeof d->id)) strcpy(d->id, v); }
		else if (!strcmp(b, "IP")) { if (!inet_aton(v, &d->ip)) d->ip.s_addr = 0; }
		else if (!strcmp(b, "MODEL")) { if (word(v, sizeof d->model)) strcpy(d->model, v); }
		else if (!strcmp(b, "TOKEN") && strlen(v) == 32 && strspn(v, "0123456789abcdefABCDEF") == 32) {
			for (int i = 0; i < 16; i++) d->tk[i] = hx(v + 2 * i);
			d->has = 1;
		}
	}
}
#define MAGIC "GWLIST1\n" /* then nonce 24, mac 16, the encrypted list */
enum { GONE = -1, SHUT = -2, PLAIN = -3 };
static int dev_read(const char *p, struct Dev *l) { /* number of devices, or GONE, SHUT (another key, or damaged), PLAIN (then ndv is set by dev_load) */
	char *b = malloc(LISTMAX + 1);
	int n = b ? rd(p, b, LISTMAX + 1) : -1, r = n < 0 ? (b && errno == ENOENT ? GONE : SHUT) : SHUT, bad;
	if (n >= 48 && !memcmp(b, MAGIC, 8)) {
		u8 *u = (u8 *)b;
		if (!crypto_aead_unlock(u + 48, u + 32, dk, u + 8, u, 8, u + 48, n - 48)) r = dev_parse(b + 48, l, &bad);
		if (r == -1) r = SHUT;
	} else if (n > 0) r = PLAIN;
	if (b) crypto_wipe(b, LISTMAX + 1);
	free(b);
	return r;
}
static void bak(char *f, int i) { snprintf(f, 256, "%s" DEVS ".bak%d", ROOT, i); }
static const char *dev_save(const struct Dev *l, int n, int keep) { /* encrypts and stores a list, then uses it; keep: the old one becomes a backup. Returns the problem or 0 */
	int max = 48 + ND * 256, k = 48;
	char *b = malloc(max), f[256], t[256], h[33];
	const char *r = "The device list cannot be written. Nothing has changed.";
	u8 *u = (u8 *)b;
	if (!b) return r;
	memcpy(b, MAGIC, 8);
	for (int i = 0; i < n; i++) {
		k += snprintf(b + k, max - k, "NAME: %s\nID: %s\n", l[i].name, l[i].id);
		if (l[i].ip.s_addr) k += snprintf(b + k, max - k, "IP: %s\n", inet_ntoa(l[i].ip));
		if (*l[i].model) k += snprintf(b + k, max - k, "MODEL: %s\n", l[i].model);
		for (int j = 0; j < 16; j++) snprintf(h + 2 * j, 3, "%02x", l[i].tk[j]);
		if (l[i].has) k += snprintf(b + k, max - k, "TOKEN: %s\n", h);
	}
	if (!rnd(b + 8, 24)) {
		crypto_aead_lock(u + 48, u + 32, dk, u + 8, u, 8, u + 48, k - 48);
		if (stage(DEVS, b, k)) {
			int ok = 1;
			snprintf(f, sizeof f, "%s" DEVS, ROOT);
			if (keep && !access(f, F_OK)) { /* the old file gets a second name, so it is never missing */
				for (int i = BAKS; i > 1; i--) { char q[256]; bak(t, i); bak(q, i - 1); rename(q, t); }
				bak(t, 1);
				ok = !link(f, t);
				if (!ok) { snprintf(t, sizeof t, "%s" DEVS ".new", ROOT); unlink(t); r = "The backup cannot be made. The device list has not changed."; }
			}
			if (ok && commit(DEVS)) { if (l != dv) memcpy(dv, l, n * sizeof *l); if (n < ndv) crypto_wipe(dv + n, (ndv - n) * sizeof *dv); ndv = n; dbad = 0; r = 0; note("device list saved, %d devices", n); }
		}
	}
	crypto_wipe(b, max); crypto_wipe(h, sizeof h);
	free(b);
	return r;
}
static void dev_load(void) {
	int n = dev_read(DEVS, dv), bad;
	dbad = 0;
	ndv = n > 0 ? n : 0;
	if (n == SHUT) dbad = 1;
	if (n != PLAIN) return;
	char *b = malloc(LISTMAX + 1); /* from an older version or written by hand: encrypt it now, without leaving a readable copy */
	if (b && rd(DEVS, b, LISTMAX + 1) > 0) n = dev_parse(b, dv, &bad);
	if (b) crypto_wipe(b, LISTMAX + 1);
	free(b);
	if (n <= 0) dbad = 1; else { ndv = n; dev_save(dv, n, 0); }
}
static void lock(void) { crypto_wipe(dk, 32); crypto_wipe(dv, sizeof dv); ndv = unlocked = dbad = 0; }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static int is_dev(const struct Dev *d, const u8 *h) { return (be32(h + 8) == (u32)strtoull(d->id, 0, 10)); }
static int dev_find(const struct Dev *want) { /* addresses change: a greeting to the whole network, every device answers with its ID */
	static long last;
	int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), one = 1;
	struct ifreq q = {0};
	if (s < 0) return 0;
	snprintf(q.ifr_name, sizeof q.ifr_name, "%s", IFACE);
	if ((last && ms_now() - last < 20000) || ioctl(s, SIOCGIFBRDADDR, &q)) { close(s); return 0; }
	last = ms_now();
	struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(MIPORT), .sin_addr = ((struct sockaddr_in *)&q.ifr_broadaddr)->sin_addr};
	if (!strcmp(IFACE, "lo")) a.sin_addr.s_addr = inet_addr("127.255.255.255"); /* tests */
	setsockopt(s, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
	sendto(s, HELLO, 32, 0, (void *)&a, sizeof a);
	long end = last + 800, left;
	int hit = 0;
	while ((left = end - ms_now()) > 0) {
		struct pollfd f = {s, POLLIN, 0};
		u8 h[64];
		socklen_t al = sizeof a;
		if (poll(&f, 1, left) <= 0) break;
		if (recvfrom(s, h, sizeof h, MSG_DONTWAIT, (void *)&a, &al) != 32 || h[0] != 0x21 || h[1] != 0x31) continue;
		for (int i = 0; i < ndv; i++) if (dv[i].has && is_dev(&dv[i], h)) { dv[i].ip = a.sin_addr; dv[i].dead = 0; hit |= &dv[i] == want; }
	}
	close(s);
	return hit;
}
static int wait_in(int s, void *b, int n, long end) {
	long left = end - ms_now();
	struct pollfd f = {s, POLLIN, 0};
	return left > 0 && poll(&f, 1, left) > 0 ? recv(s, b, n, MSG_DONTWAIT) : -1;
}
static int greet(const struct Dev *d, u8 *h) { /* a connected socket if this very device is there */
	struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(MIPORT), .sin_addr = d->ip};
	if (!d->ip.s_addr) return -1;
	int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (s < 0) return -1;
	if (!connect(s, (void *)&a, sizeof a)) for (int i = 0; i < 2; i++) {
		if (send(s, HELLO, 32, 0) != 32) break;
		if (wait_in(s, h, 64, ms_now() + 400) == 32 && h[0] == 0x21 && h[1] == 0x31 && is_dev(d, h)) return s;
	}
	close(s);
	return -1;
}
static int miio(struct Dev *d, const char *method, const char *params) { /* like hub(): the reply is in ans; 0: result, 1: error reply, -1: none */
	static u32 seq;
	u8 b[1100], key[16], iv[16], x[32], h[64];
	int s = greet(d, h), n;
	mierr = "not reachable";
	if (s < 0 && (!dev_find(d) || (s = greet(d, h)) < 0)) { d->dead = ms_now(); return -1; }
	d->dead = 0;
	md5(d->tk, 16, key);
	memcpy(x, key, 16); memcpy(x + 16, d->tk, 16);
	md5(x, 32, iv);
	aes_key(key);
	mierr = "it is there but does not accept the command, the token may be out of date";
	for (int tries = 0; tries < 2; tries++) {
		u32 id = (now() % 100000) * 1000 + ++seq % 1000, st = be32(h + 12) + 1 + tries;
		n = snprintf((char *)b + 32, 1000, "{\"id\":%u,\"method\":\"%s\",\"params\":%s}", id, method, params) + 1;
		if (n > 990) { mierr = "request too long"; break; }
		int pad = 16 - n % 16;
		memset(b + 32 + n, pad, pad);
		n += pad;
		memcpy(x, iv, 16);
		for (int i = 0; i < n; i += 16) {
			for (int j = 0; j < 16; j++) b[32 + i + j] ^= x[j];
			aes_block(b + 32 + i, 0);
			memcpy(x, b + 32 + i, 16);
		}
		memcpy(b, "\x21\x31\0\0\0\0\0\0", 8);
		b[2] = (n + 32) >> 8; b[3] = n + 32;
		memcpy(b + 4, h + 4, 8); /* unknown field and device ID, as in the greeting */
		for (int i = 0; i < 4; i++) b[12 + i] = st >> (24 - 8 * i);
		memcpy(b + 16, d->tk, 16);
		md5(b, n + 32, x);
		memcpy(b + 16, x, 16);
		send(s, b, n + 32, 0);
		for (long end = ms_now() + 900; (n = wait_in(s, ans, sizeof ans - 1, end)) >= 0;) {
			u8 *r = (u8 *)ans, sum[16];
			if (n < 48 || n % 16) continue;
			memcpy(sum, r + 16, 16); memcpy(r + 16, d->tk, 16);
			md5(r, n, x);
			if (memcmp(sum, x, 16)) continue; /* not from someone who knows the token */
			n -= 32;
			memmove(r, r + 32, n);
			memcpy(x, iv, 16);
			for (int i = 0; i < n; i += 16) {
				u8 c[16];
				memcpy(c, r + i, 16);
				aes_block(r + i, 1);
				for (int j = 0; j < 16; j++) r[i + j] ^= x[j];
				memcpy(x, c, 16);
			}
			pad = r[n - 1];
			if (pad < 1 || pad > 16) continue;
			r[n - pad] = 0;
			for (char *q = ans; (q = strstr(q, "\"id\":"));) if ((u32)strtoul(q += 5, 0, 10) == id) {
				close(s);
				mierr = 0;
				return !strstr(ans, "\"result\":");
			}
		}
	}
	close(s);
	return -1;
}
static int jnum(const char *p, int *v) { /* number or true/false; 0 if there is none */
	p += strspn(p, " \"");
	if (!strncmp(p, "true", 4) || !strncmp(p, "on", 2)) { *v = 1; return 1; }
	if (!strncmp(p, "false", 5) || !strncmp(p, "off", 3)) { *v = 0; return 1; }
	if (*p != '-' && !isdigit((u8)*p)) return 0;
	*v = atoi(p);
	return 1;
}
static int obj_num(const char *o, const char *e, const char *k, int *v) { const char *p = strstr(o, k); return p && p < e && jnum(p + strlen(k), v); }
static int dev_get(struct Dev *d, int *v, int *have) { /* 0: got at least the on/off state */
	char p[700];
	*have = 0;
	if (d->via != 2) {
		int n = 0;
		for (int i = 0; i < NP; i++) if (MD[d->md].pr[i][0]) n += snprintf(p + n, sizeof p - n, "%s{\"did\":\"%s\",\"siid\":%d,\"piid\":%d}", n ? "," : "[", d->id, MD[d->md].pr[i][0], MD[d->md].pr[i][1]);
		snprintf(p + n, sizeof p - n, "]");
		int r = miio(d, "get_properties", p);
		if (r < 0 && (d->via || d->dead || MD[d->md].plug)) return -1; /* an older lamp may leave the unknown command unanswered */
		if (!r) for (const char *o = strstr(ans, "\"result\":"), *e; o && (o = strchr(o, '{')); o = e) {
			int si, pi, c = 0, x;
			if (!(e = strchr(o, '}'))) break;
			obj_num(o, e, "\"code\":", &c);
			if (c || !obj_num(o, e, "\"siid\":", &si) || !obj_num(o, e, "\"piid\":", &pi) || !obj_num(o, e, "\"value\":", &x)) continue;
			for (int i = 0; i < NP; i++) if (MD[d->md].pr[i][0] == si && MD[d->md].pr[i][1] == pi) { v[i] = x; *have |= 1 << i; }
		}
		if (*have & 1) { d->via = 1; return 0; }
		if (d->via || MD[d->md].plug) { mierr = "it answered, but not with its state"; return -1; }
	}
	int ceil = !MD[d->md].pr[RGB][0];
	if (miio(d, "get_prop", ceil ? "[\"power\",\"bright\",\"ct\",\"active_mode\",\"nl_br\"]" : "[\"power\",\"bright\",\"ct\",\"rgb\",\"color_mode\"]")) { if (!mierr) mierr = "it answered, but not with its state"; return -1; }
	const char *q = strstr(ans, "\"result\":");
	int a[5] = {0}, ok = 0;
	q = q ? strchr(q, '[') : 0;
	for (int i = 0; q && i < 5; i++) { if (jnum(q + 1, &a[i])) ok |= 1 << i; q = strchr(q + 1, ','); }
	if (!(ok & 1)) { mierr = "it answered, but not with its state"; return -1; }
	d->via = 2;
	*have = ok & 7;
	v[ON] = a[0]; v[BR] = a[1]; v[CT] = a[2];
	if (ceil) {
		if (ok & 8) { v[MODE] = a[3] ? 2 : 1; *have |= 1 << MODE; if (a[3] && a[4] > 0) v[BR] = a[4]; } /* the night light has its own brightness */
	} else {
		if (ok & 8) { v[RGB] = a[3]; *have |= 1 << RGB; }
		if (ok & 16) { v[MODE] = a[4] == 2 ? 2 : 1; *have |= 1 << MODE; }
	}
	return 0;
}
static void api_devs(void) { /* the token never goes out */
	P("[");
	for (int i = 0; i < ndv; i++) {
		P("%s{\"i\":%d,\"name\":", i ? "," : "", i); J(dv[i].name); P(",\"id\":"); J(dv[i].id); P(",\"model\":"); J(dv[i].model); P(",\"tok\":%d,\"ip\":", dv[i].has); J(dv[i].ip.s_addr ? inet_ntoa(dv[i].ip) : "");
		int m = dv[i].has ? dv[i].md : -1;
		if (m >= 0) P(",\"plug\":%d,\"ct\":[%d,%d],\"rgb\":%d", MD[m].plug, MD[m].ct0, MD[m].ct1, MD[m].pr[RGB][0] != 0);
		P("}");
	}
	P("]");
}
static void api_dev(int i, int force) {
	int v[NP], h;
	if (i < 0 || i >= ndv || !dv[i].has || dv[i].md < 0) return;
	struct Dev *d = &dv[i];
	mierr = d->why;
	int r = !force && d->dead && ms_now() - d->dead < 60000 ? -1 : dev_get(d, v, &h); /* this program does one thing at a time, so do not keep waiting for a lamp without power */
	if (r) { if (!d->dead) d->dead = ms_now(); d->why = mierr; }
	P("{\"ok\":%d,\"ip\":", !r); J(inet_ntoa(d->ip));
	if (r) { P(",\"r\":"); J(mierr ? mierr : ""); }
	else { P(",\"via\":%d", d->via); for (int k = 0; k < NP; k++) if (h >> k & 1) P(",\"%s\":%d", PN[k], v[k]); }
	P("}");
}
static void do_dev(int i, int k, int v) { /* only the listed properties of the listed devices, only within their range */
	char p[200];
	static const int lo[] = {0, 1, 0, 1, 1}, hi[] = {1, 100, 0, 0xFFFFFF, 2};
	if (i < 0 || i >= ndv || !dv[i].has || dv[i].md < 0 || k < 0 || k > MODE || !MD[dv[i].md].pr[k][0] || v < (k == CT ? MD[dv[i].md].ct0 : lo[k]) || v > (k == CT ? MD[dv[i].md].ct1 : hi[k])) { P("{\"ok\":0,\"r\":\"unknown action\"}"); return; }
	struct Dev *d = &dv[i];
	int r = 0, t[NP], h;
	if (!d->via) r = dev_get(d, t, &h); /* which kind of command does it understand? */
	if (!r && d->via == 1) {
		char w[16];
		if (k == ON) strcpy(w, v ? "true" : "false"); else snprintf(w, sizeof w, "%d", v);
		snprintf(p, sizeof p, "[{\"did\":\"%s\",\"siid\":%d,\"piid\":%d,\"value\":%s}]", d->id, MD[d->md].pr[k][0], MD[d->md].pr[k][1], w);
		r = miio(d, "set_properties", p);
		int c = 0;
		char *q = r ? 0 : strstr(ans, "\"code\":");
		if (q) c = atoi(q + 7);
		if (c < 0) r = 1;
	} else if (!r) {
		static const char *M[] = {"set_power", "set_bright", "set_ct_abx", "set_rgb", "set_power"};
		if (k == ON) snprintf(p, sizeof p, "[\"%s\",\"smooth\",500]", v ? "on" : "off");
		else if (k == MODE) snprintf(p, sizeof p, "[\"on\",\"smooth\",500,%d]", v == 2 && !MD[d->md].pr[RGB][0] ? 5 : 1);
		else snprintf(p, sizeof p, "[%d,\"smooth\",500]", v);
		r = miio(d, M[k], p);
	}
	if (!r && (h = hist_dev(d->id, strlen(d->id), 0))) hist_add(h, H_SWITCH + k, k == RGB ? 0 : v, 0);
	P("{\"ok\":%d,\"r\":", !r); J(!r ? "" : r < 0 && mierr ? mierr : "the device refused it"); P("}");
}

/* ---------- Bluetooth readings ----------
 * silabs_ncp_bt sends each decrypted reading through miio_agent to miio_client, over TCP on the loopback interface.
 * We only listen to that traffic; no stock program is touched. Everything but the readings is dropped at once. */
static int CLOUDPORT = 54322, bl = -1, btnew;
static struct Bt { char did[24]; long t; int v[3]; long at[3], st; int sig; } bt[16]; /* temperature x 10, humidity x 10, battery %; at: when, 0 = never; sig, st: signal in dBm and when */
#define BTSIG 3900 /* the gateway reports the signal about every 20 minutes; after three missed reports it is not shown */
#define BTFILE "/tmp/gwinfo.bt" /* in memory, so it is gone after a reboot and costs no flash */
static long btsince;
static void bt_back(void) {
	if (!back(BTFILE, bt, sizeof bt)) return;
	for (int i = 0; i < (int)(sizeof bt / sizeof *bt); i++) {
		int ok = memchr(bt[i].did, 0, sizeof bt[i].did) && !strncmp(bt[i].did, "blt.", 4) && bt[i].t >= 0 && bt[i].t <= now() + 60 && bt[i].st >= 0 && bt[i].st <= now() + 60;
		if (!ok) memset(&bt[i], 0, sizeof bt[i]);
	}
}
static void bt_open(void) {
	struct sock_filter f[] = { /* TCP to the port of miio_client, not a fragment */
		BPF_STMT(BPF_LD | BPF_B | BPF_ABS, 9), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 6, 0, 6),
		BPF_STMT(BPF_LD | BPF_H | BPF_ABS, 6), BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, 0x1fff, 4, 0),
		BPF_STMT(BPF_LDX | BPF_B | BPF_MSH, 0),
		BPF_STMT(BPF_LD | BPF_H | BPF_IND, 2), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, CLOUDPORT, 0, 1),
		BPF_STMT(BPF_RET | BPF_K, 0xffff), BPF_STMT(BPF_RET | BPF_K, 0)};
	struct sock_fprog g = {sizeof f / sizeof *f, f};
	struct sockaddr_ll a = {.sll_family = AF_PACKET, .sll_protocol = htons(ETH_P_IP), .sll_ifindex = if_nametoindex("lo")};
	int sz = 65536;
	btsince = mono();
	if ((bl = socket(AF_PACKET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)) < 0) return; /* protocol 0: nothing arrives before the filter is on */
	setsockopt(bl, SOL_SOCKET, SO_RCVBUF, &sz, sizeof sz);
	if (setsockopt(bl, SOL_SOCKET, SO_ATTACH_FILTER, &g, sizeof g) || bind(bl, (void *)&a, sizeof a)) { close(bl); bl = -1; }
}
static struct Bt *bt_get(const char *d, int dn) {
	int s = 0;
	#define SEEN(i) (bt[i].t > bt[i].st ? bt[i].t : bt[i].st)
	if (dn < 1 || dn >= (int)sizeof bt[0].did) return 0;
	for (int i = 0; i < (int)(sizeof bt / sizeof *bt); i++) {
		if (!strncmp(bt[i].did, d, dn) && !bt[i].did[dn]) return &bt[i];
		if (SEEN(i) < SEEN(s)) s = i; /* free or oldest slot */
	}
	memset(&bt[s], 0, sizeof bt[s]);
	memcpy(bt[s].did, d, dn);
	return &bt[s];
}
static void bt_set(const char *d, int dn, int k, int v) {
	static const int lo[] = {-400, 0, 0}, hi[] = {1000, 1000, 100};
	struct Bt *b = v < lo[k] || v > hi[k] ? 0 : bt_get(d, dn);
	if (!b) return;
	b->v[k] = v;
	b->t = b->at[k] = now();
	btnew = 1;
	hist_val(d, dn, H_TEMP + k, v);
}
static void bt_sig(const char *d, int dn, int v) { /* does not touch the time of the reading */
	struct Bt *b = v >= 0 || v < -127 ? 0 : bt_get(d, dn);
	if (!b) return;
	b->sig = v;
	b->st = now();
	btnew = 1;
	hist_val(d, dn, H_SIG, v);
}
static int tenths(float f) { return f > -1000 && f < 1000 ? (int)(f * 10 + (f < 0 ? -.5f : .5f)) : 99999; }
static int dec10(const char *p) { /* the same from text, "-3.25" is -33 */
	int neg = *p == '-', v;
	p += neg;
	if (!isdigit((u8)*p) || strspn(p, "0123456789") > 3) return 99999;
	for (v = 0; isdigit((u8)*p); p++) v = v * 10 + *p - '0';
	v *= 10;
	if (*p == '.' && isdigit((u8)p[1])) { v += p[1] - '0'; if (p[2] >= '5' && p[2] <= '9') v++; }
	return neg ? -v : v;
}
static void bt_event(const char *d, int dn, int eid, const char *x, int xn) { /* little-endian values */
	u8 b[4];
	int n = 0;
	for (int c; n < 4 && 2 * n + 1 < xn && (c = hx(x + 2 * n)) >= 0; n++) b[n] = c;
	#define S16(o) (int16_t)(b[o] | b[(o) + 1] << 8)
	u32 u = n == 4 ? b[0] | b[1] << 8 | b[2] << 16 | (u32)b[3] << 24 : 0;
	float f;
	memcpy(&f, &u, 4);
	if ((eid == 0x1004 || eid == 0x100D) && n >= 2) bt_set(d, dn, 0, S16(0));
	if (eid == 0x1006 && n >= 2) bt_set(d, dn, 1, S16(0));
	if (eid == 0x100D && n == 4) bt_set(d, dn, 1, S16(2));
	if ((eid == 0x100A || eid == 0x4803 || eid == 0x4C03) && n) bt_set(d, dn, 2, b[0]);
	if (eid == 0x4C01 && n == 4) bt_set(d, dn, 0, tenths(f)); /* 0x4000 + service << 10 + property, see miot-spec.org */
	if (eid == 0x4C02 && n == 1) bt_set(d, dn, 1, b[0] * 10);
	if ((eid == 0x4C08 || eid == 0x4C02) && n == 4) bt_set(d, dn, 1, tenths(f));
}
static void bt_msg(char *m) { /* one message */
	char *d = strstr(m, "\"did\":\"blt."), *q;
	if (!d) return;
	d += 7;
	int dn = strcspn(d, "\"");
	if (strstr(m, "\"_sync.ble_keep_alive\"")) for (q = m; (q = strchr(q + 1, '{'));) { /* a list of did and rssi */
		char *e = strchr(q, '}'), *i = strstr(q, "\"did\":\"blt.");
		int v;
		if (e && i && i < e && obj_num(q, e, "\"rssi\":", &v)) bt_sig(i + 7, strcspn(i + 7, "\""), v);
	}
	else if (strstr(m, "\"_async.ble_event\"")) for (q = m; (q = strstr(q, "\"eid\":"));) {
		int eid = atoi(q += 6);
		char *n = strstr(q, "\"eid\":"), *x = strstr(q, "\"edata\":\"");
		if (x && (!n || x < n)) bt_event(d, dn, eid, x + 9, strcspn(x + 9, "\""));
	}
	else if (strstr(m, "\"properties_changed\"")) for (q = m; (q = strchr(q + 1, '{'));) {
		char *e = strchr(q, '}'), *v = strstr(q, "\"value\":"), *i = strstr(q, "\"did\":\"blt.");
		int si, pi;
		if (!e || !v || v > e || !i || i > e || !obj_num(q, e, "\"siid\":", &si) || !obj_num(q, e, "\"piid\":", &pi)) continue;
		i += 7;
		pi %= 1000;
		dn = strcspn(i, "\"");
		if (si == 3 && pi == 1) bt_set(i, dn, 0, dec10(v + 8));
		if (si == 3 && pi == 2) bt_set(i, dn, 1, dec10(v + 8));
		if (si == 2 && pi == 3) bt_set(i, dn, 2, atoi(v + 8));
	}
}
static void bt_read(void) {
	static u8 b[16384];
	struct sockaddr_ll a;
	socklen_t al = sizeof a;
	int n = recvfrom(bl, b, sizeof b - 1, 0, (void *)&a, &al), h, t;
	if (n < 40 || a.sll_pkttype == PACKET_OUTGOING) return; /* on loopback every packet is seen twice */
	h = (b[0] & 15) * 4;
	if (h < 20 || h + 20 > n) return;
	t = h + (b[h + 12] >> 4) * 4;
	if ((b[2] << 8 | b[3]) < n) n = b[2] << 8 | b[3];
	if (t >= n) return;
	b[n] = 0;
	for (int i = t; i < n; i++) if (!b[i]) b[i] = ' ';
	for (char *m = (char *)b + t, *e; m; m = e) { /* several messages may share a packet */
		char s = 0;
		e = strstr(m + 1, "}{");
		if (e) { s = *++e; *e = 0; }
		bt_msg(m);
		if (e) *e = s;
	}
	memset(b, 0, n); /* other messages may hold keys */
	if (btnew) { btnew = 0; keep(BTFILE, bt, sizeof bt); }
}
static void hist_tick(void) {
	static long t;
	if (hnew && mono() - hkept >= 20) hist_keep();
	if (mono() - hflushed >= HFLUSH || (hn > HN * 3 / 4 && mono() - hflushed >= 600)) hist_flush();
	if (t && mono() - t < HTICK) return;
	t = mono();
	hist_dates();
	hist_wifi();
	for (int i = 0, d; i < (int)(sizeof bt / sizeof *bt); i++) /* three missed signs of life, as on the dashboard */
		if (bl >= 0 && *bt[i].did && (d = hist_find(bt[i].did, strlen(bt[i].did))) && !hd[d].quiet && ago(SEEN(i), btsince) > BTSIG) { hd[d].quiet = 1; hist_add(d, H_SILENT, 0, 0); }
	for (int i = 0, d; i < NL; i++)
		if (mqst && *lk[i].did && (d = hist_find(lk[i].did, strlen(lk[i].did))) && !hd[d].quiet && ago(lk[i].t, mqsince) > ZBQUIET) { hd[d].quiet = 1; hist_add(d, H_SILENT, 0, 0); }
}
static void api_bt(void) {
	static const char *k[] = {"temp", "hum", "bat"};
	int c = 0;
	P("{\"on\":%d,\"now\":%ld,\"d\":[", bl >= 0, now()); /* ago: since anything was heard from it */
	for (int i = 0; i < (int)(sizeof bt / sizeof *bt); i++) if (*bt[i].did) {
		P("%s{\"did\":", c++ ? "," : ""); J(bt[i].did); P(",\"t\":%ld,\"ago\":%ld", bt[i].t, ago(bt[i].t > bt[i].st ? bt[i].t : bt[i].st, btsince));
		for (int j = 0; j < 3; j++) if (bt[i].at[j]) P(",\"%s\":%d", k[j], bt[i].v[j]);
		if (bt[i].st && now() - bt[i].st < BTSIG) P(",\"rssi\":%d,\"st\":%ld", bt[i].sig, bt[i].st);
		P("}");
	}
	P("]}");
}

/* ---------- network discovery ---------- */
static void row(struct in_addr ip, const char *src, const char *txt, int n) {
	P("%s[", first++ ? "," : ""); J(inet_ntoa(ip)); P(","); J(src); P(","); Jn(txt, n); P("]");
}
static int dn(const u8 *m, int n, int o, char *r, int rn) { /* DNS name; returns the position after it */
	int end = -1, k = 0, hops = 0;
	while (o < n) {
		int l = m[o];
		if (l >= 192) { if (o + 1 >= n || ++hops > 10) return -1; if (end < 0) end = o + 2; o = (l & 63) << 8 | m[o + 1]; continue; }
		if (!l) { r[k] = 0; return end < 0 ? o + 1 : end; }
		if (o + 1 + l > n || k + l + 2 > rn) return -1;
		if (k) r[k++] = '.';
		memcpy(r + k, m + o + 1, l);
		k += l; o += l + 1;
	}
	return -1;
}
static const char *vendor(const char *mac) { /* maker by the first three bytes */
	char o[7];
	if (strlen(mac) != 17) return "";
	snprintf(o, sizeof o, "%.2s%.2s%.2s", mac, mac + 3, mac + 6);
	for (int i = 0; i < 6; i++) o[i] = tolower((u8)o[i]);
	for (size_t i = 0; i < sizeof VEND / sizeof *VEND; i++) for (const char *p = VEND[i].oui; *p; p += 6) if (!memcmp(p, o, 6)) return VEND[i].name;
	return "";
}
static void api_lan(void) {
	int ty[2]; /* Tuya devices announce themselves every few seconds on these ports */
	for (int i = 0; i < 2; i++) {
		int yes = 1;
		struct sockaddr_in t = {.sin_family = AF_INET, .sin_port = htons(6666 + i)};
		ty[i] = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
		setsockopt(ty[i], SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
		if (bind(ty[i], (void *)&t, sizeof t)) { close(ty[i]); ty[i] = -1; }
	}
	int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), one = 1;
	struct ifreq q = {0};
	snprintf(q.ifr_name, sizeof q.ifr_name, "%s", IFACE);
	u32 ip = 0, mask = 0;
	if (!ioctl(s, SIOCGIFADDR, &q)) ip = ntohl(((struct sockaddr_in *)&q.ifr_addr)->sin_addr.s_addr);
	if (!ioctl(s, SIOCGIFNETMASK, &q)) mask = ntohl(((struct sockaddr_in *)&q.ifr_netmask)->sin_addr.s_addr);
	setsockopt(s, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
	struct in_addr me = {htonl(ip)};
	if (ip) setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &me, sizeof me);
	struct sockaddr_in a = {.sin_family = AF_INET};
	P("{\"ip\":"); J(inet_ntoa(me)); P(",\"r\":[");
	first = 0;
	#define TO(ad, po, d, l) (a.sin_addr.s_addr = ad, a.sin_port = htons(po), sendto(s, d, l, MSG_DONTWAIT, (void *)&a, sizeof a))
	if (ip && mask >= 0xFFFFFE00) for (u32 h = (ip & mask) + 1; h < (ip | ~mask); h++) if (h != ip) TO(htonl(h), 9, "", 0); /* only to fill the ARP table */
	static const char Y[] = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1982\r\nMAN: \"ssdp:discover\"\r\nST: wifi_bulb\r\n\r\n";
	static const char U[] = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\nST: upnp:rootdevice\r\n\r\n";
	static const u8 D[] = "\0\0\0\0\0\5\0\0\0\0\0\0"
		"\5_miio\4_udp\5local\0\0\14\200\1" "\13_googlecast\4_tcp\5local\0\0\14\200\1" "\4_hap\4_tcp\5local\0\0\14\200\1"
		"\5_http\4_tcp\5local\0\0\14\200\1" "\10_airplay\4_tcp\5local\0\0\14\200\1";
	for (int i = 0; i < 2; i++) {
		TO(ip ? htonl(ip | ~mask) : INADDR_BROADCAST, 54321, HELLO, 32);
		TO(inet_addr("239.255.255.250"), 1982, Y, sizeof Y - 1);
		TO(inet_addr("239.255.255.250"), 1900, U, sizeof U - 1);
		TO(inet_addr("224.0.0.251"), 5353, D, sizeof D - 1);
		struct timespec t0, t;
		clock_gettime(CLOCK_MONOTONIC, &t0);
		for (;;) {
			clock_gettime(CLOCK_MONOTONIC, &t);
			int left = (i ? 5000 : 1300) - (t.tv_sec - t0.tv_sec) * 1000 - (t.tv_nsec - t0.tv_nsec) / 1000000;
			struct pollfd f[3] = {{s, POLLIN, 0}, {ty[0], POLLIN, 0}, {ty[1], POLLIN, 0}};
			if (left <= 0 || poll(f, 3, left) <= 0) break;
			char m[1500];
			for (int k = 0; k < 2; k++) if (f[1 + k].revents) {
				struct sockaddr_in w;
				socklen_t wl = sizeof w;
				int c = recvfrom(ty[k], m, sizeof m, MSG_DONTWAIT, (void *)&w, &wl);
				if (c >= 16 && on < sizeof out - 4096 && (!memcmp(m, "\0\0\x55\xAA", 4) || !memcmp(m, "\0\0\x66\x99", 4))) row(w.sin_addr, "tuya", "Tuya", 4);
			}
			if (!f[0].revents) continue;
			struct sockaddr_in r;
			socklen_t rl = sizeof r;
			int n = recvfrom(s, m, sizeof m - 1, MSG_DONTWAIT, (void *)&r, &rl);
			if (n < 0) continue; /* e.g. ICMP rejection */
			if (on > sizeof out - 4096) break;
			m[n] = 0;
			int po = ntohs(r.sin_port);
			if (po == 54321 && n >= 32 && m[0] == 0x21) { /* the responding device's token is deliberately not printed */
				char t2[40];
				snprintf(t2, sizeof t2, "did %u", (u32)be((u8 *)m + 8, 4));
				row(r.sin_addr, "miio", t2, strlen(t2));
			} else if (!strncmp(m, "HTTP/1.1 200", 12)) {
				static const char *H[] = {"\nmodel:", "\nMODEL:", "\nSERVER:", "\nServer:", "\nserver:", 0};
				int yee = strstr(m, "yeelight://") != 0;
				for (int k = 0; H[k]; k++) {
					char *p = strstr(m, H[k]);
					if (!p) continue;
					p += strlen(H[k]) + strspn(p + strlen(H[k]), " ");
					row(r.sin_addr, yee ? "yeelight" : "upnp", p, strcspn(p, "\r\n"));
					break;
				}
			} else if (po == 5353 && n > 12) {
				u8 *z = (u8 *)m;
				int o = 12, qd = be(z + 4, 2), an = be(z + 6, 2);
				char nm[256], tg[256];
				while (qd-- > 0 && o > 0) { o = dn(z, n, o, nm, sizeof nm); if (o > 0) o += 4; }
				while (an-- > 0 && o > 0) {
					o = dn(z, n, o, nm, sizeof nm);
					if (o < 0 || o + 10 > n) break;
					int ty = be(z + o, 2), l = be(z + o + 8, 2);
					o += 10;
					if (o + l > n) break;
					if (ty == 12 && dn(z, n, o, tg, sizeof tg) > 0) { char *c = strstr(tg, "._"); if (c) row(r.sin_addr, "mdns", tg, strlen(tg)); }
					o += l;
				}
			}
		}
	}
	close(s);
	for (int i = 0; i < 2; i++) if (ty[i] >= 0) close(ty[i]);
	P("],\"arp\":[");
	char *b = malloc(16384);
	int n = 0;
	if (b && rd("/proc/net/arp", b, 16384) > 0) for (char *l = strchr(b, '\n'); l && l[1]; l = strchr(l + 1, '\n')) {
		char i[32], m[32], fl[16];
		const char *q = word_to(word_to(l + 1, i, sizeof i), fl, sizeof fl); /* address, type, flags, MAC */
		word_to(word_to(q, fl, sizeof fl), m, sizeof m);
		if (*m && strtol(fl, 0, 16) & 2) { P("%s[", n++ ? "," : ""); J(i); P(","); J(m); P(","); J(vendor(m)); P("]"); }
	}
	free(b);
	P("]}");
}
static void api_aps(void) {
	static char b[8192];
	char *a[] = {"wpa_cli", "-i", (char *)IFACE, "scan", 0}, *r[] = {"wpa_cli", "-i", (char *)IFACE, "scan_results", 0};
	run(a, b, sizeof b, 1500);
	sleep(3);
	run(r, b, sizeof b, 1500);
	P("[");
	int n = 0;
	for (char *l = strchr(b, '\n'); l && l[1]; l = strchr(l + 1, '\n')) {
		char *c[5];
		int k = 0;
		for (char *p = l + 1; k < 5; p++) { c[k++] = p; p += strcspn(p, "\t\n"); if (*p != '\t') break; }
		if (k < 4) continue;
		P("%s[%d,%d,", n++ ? "," : "", atoi(c[1]), atoi(c[2])); Jn(c[3], strcspn(c[3], "\t\n")); P(",");
		if (k > 4) Jn(c[4], strcspn(c[4], "\n")); else P("\"\"");
		P("]");
	}
	P("]");
}

/* ---------- control ---------- */
static int put(const char *p, const char *v) {
	char f[256];
	snprintf(f, sizeof f, "%s%s", ROOT, p);
	int fd = open(f, O_WRONLY | O_CLOEXEC), r = fd >= 0 && write(fd, v, strlen(v)) > 0;
	if (fd >= 0) close(fd);
	return r;
}
static void acted(int type, int v, int r) { if (!r) hist_add(0, type, v, 0); emit(r); }
static void act(const char *c, int v) {
	char p[200];
	if (!strcmp(c, "led") && v >= 0 && v < 8) {
		int ok = put("/sys/class/gpio/gpio57/value", v & 1 ? "1" : "0") & put("/sys/class/gpio/gpio56/value", v & 2 ? "1" : "0") & put("/sys/class/gpio/gpio54/value", v & 4 ? "1" : "0");
		P("{\"ok\":%d,\"r\":\"%s\"}", ok, ok ? "" : "cannot write the LED pins");
	} else if (!strcmp(c, "night") && (v == 0 || v == 1)) {
		snprintf(p, sizeof p, "[{\"did\":\"%s\",\"siid\":6,\"piid\":6,\"value\":%d}]", did(), v);
		acted(H_NIGHT, v, hub(APP, "set_properties", p));
	} else if (!strcmp(c, "arm") && v >= 0 && v < 4) {
		snprintf(p, sizeof p, "[{\"did\":\"%s\",\"siid\":3,\"piid\":1,\"value\":%d}]", did(), v);
		acted(H_ARM, v, hub(APP, "set_properties", p));
	} else if (!strcmp(c, "beep") && v >= 0 && v < 4) { /* 0: stop, 1–3: volume, 1 second */
		int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0), ok = 0;
		struct sockaddr_un u = {.sun_family = AF_UNIX};
		snprintf(u.sun_path, sizeof u.sun_path, "%s/tmp/miio_agent.socket", ROOT);
		if (!connect(s, (void *)&u, sizeof u)) {
			char m[160], w[24] = "stop_alarm";
			if (v) snprintf(w, sizeof w, "start_alarm,1,%d", v);
			int n = snprintf(m, sizeof m, "{\"id\":%ld,\"_to\":1,\"method\":\"local.status\",\"params\":\"%s\"}", now() % 1000000, w);
			ok = send(s, m, n, MSG_NOSIGNAL) == n;
			usleep(100000);
		}
		close(s);
		P("{\"ok\":%d,\"r\":\"%s\"}", ok, ok ? "sent" : "the internal channel is unavailable");
	} else if (!strcmp(c, "reboot") && v == 1) {
		P("{\"ok\":1,\"r\":\"\"}");
	} else P("{\"ok\":0,\"r\":\"unknown action\"}");
}

/* ---------- layout of the dashboard ---------- */
static int body(int fd, const char *r, const char *got, char *b, int max) { /* r: headers, got: what has arrived of the body so far. Returns its length or -1 */
	const char *c = strcasestr(r, "\r\ncontent-length:");
	int want = c ? atoi(c + 17) : 0, n = strlen(got), k;
	if (want < 1 || want >= max || n > want) return -1;
	memcpy(b, got, n);
	for (long end = ms_now() + 8000; n < want && (k = wait_in(fd, b + n, want - n, end)) > 0;) n += k;
	b[n] = 0;
	return n == want && strlen(b) == (size_t)n ? n : -1;
}
static void done(const char *r) { P("{\"ok\":%d,\"r\":", !r); J(r ? r : ""); P("}"); }
#define LAYOUT OWNDIR "/gwinfo.layout"
enum { LAYMAX = 6000 };
static int lay_ok(const char *b, int n) { /* a JSON object of plain names; it goes back to the browser as it is */
	return n > 1 && n < LAYMAX && b[0] == '{' && b[n - 1] == '}' && (int)strspn(b, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.:-{}[]\",") == n;
}
static void api_layout(void) {
	char b[LAYMAX + 1];
	int n = rd(LAYOUT, b, sizeof b);
	P("%s", lay_ok(b, n) ? b : "{}");
}
static void do_layout(int fd, const char *r, const char *got) {
	char b[LAYMAX + 1], old[LAYMAX + 1];
	int n = body(fd, r, got, b, LAYMAX);
	if (!lay_ok(b, n)) done("not a layout");
	else if (rd(LAYOUT, old, sizeof old) == n && !memcmp(old, b, n)) done(0); /* spare the flash */
	else done(stage(LAYOUT, b, n) && commit(LAYOUT) ? 0 : "cannot write the file");
}

/* ---------- settings: the device list and its backups ---------- */
static int dev_same(const struct Dev *a, const struct Dev *b) { return !strcmp(a->name, b->name) && !strcmp(a->model, b->model) && a->ip.s_addr == b->ip.s_addr && a->has == b->has && !memcmp(a->tk, b->tk, 16); }
static void do_devs(int fd, const char *r, const char *got, int store) { /* adds an uploaded list to the present one; without store it only tells what would happen */
	char *b = malloc(LISTMAX);
	struct Dev *in = calloc(ND, sizeof *in), *m = calloc(ND, sizeof *m);
	u8 hit[ND] = {0};
	int n = b && in && m ? body(fd, r, got, b, LISTMAX) : -1, bad = 0, nm = ndv, cnt[3] = {0};
	const char *e = 0;
	if (n < 0) e = "The file did not arrive in one piece, or it is larger than 64 kB.";
	else if ((n = dev_parse(b, in, &bad)) < 0) e = "The file lists more than 128 devices.";
	else if (!n) e = "There are no devices in this file. It has to be a text file with the list shown by Xiaomi Cloud Tokens Extractor, not its JSON output.";
	if (!e) memcpy(m, dv, sizeof dv);
	for (int i = 0; !e && i < n; i++) {
		int k = 0;
		while (k < nm && strcmp(m[k].id, in[i].id)) k++;
		if (k == ND) { e = "Together with the present devices this is more than 128."; break; }
		hit[k] = 1;
		if (k == nm) { m[nm++] = in[i]; continue; }
		struct Dev *d = &m[k]; /* the new list wins, but what it does not state stays */
		if (*in[i].name) strcpy(d->name, in[i].name);
		if (*in[i].model) strcpy(d->model, in[i].model);
		if (in[i].has) { d->has = 1; memcpy(d->tk, in[i].tk, 16); }
		if (in[i].ip.s_addr && !(d->via && !d->dead)) d->ip = in[i].ip; /* an address that works is better than the one in the file */
		dev_model(d);
	}
	if (!e) {
		for (int i = 0; i < nm; i++) if (hit[i]) {
			int st = i >= ndv ? 0 : dev_same(&m[i], &dv[i]) ? 2 : 1;
			hit[i] = 1 + st;
			cnt[st]++;
			if (st == 1) { m[i].via = 0; m[i].dead = 0; }
		}
		if (store && cnt[0] + cnt[1]) e = dev_save(m, nm, 1);
	}
	if (e) done(e);
	else {
		P("{\"ok\":1,\"new\":%d,\"upd\":%d,\"same\":%d,\"bad\":%d,\"list\":[", cnt[0], cnt[1], cnt[2], bad);
		for (int i = 0, c = 0; i < nm; i++) if (hit[i]) { P("%s{\"st\":%d,\"name\":", c++ ? "," : "", hit[i] - 1); J(m[i].name); P(",\"model\":"); J(m[i].model); P(",\"tok\":%d,\"ctl\":%d}", m[i].has, m[i].has && m[i].md >= 0); }
		P("]}");
	}
	if (b) crypto_wipe(b, LISTMAX);
	if (in) crypto_wipe(in, ND * sizeof *in);
	if (m) crypto_wipe(m, ND * sizeof *m);
	free(b); free(in); free(m);
}
static void do_devdel(int i) {
	struct Dev *m = calloc(ND, sizeof *m);
	if (!m || i < 0 || i >= ndv) { free(m); done("unknown device"); return; }
	memcpy(m, dv, i * sizeof *m);
	memcpy(m + i, dv + i + 1, (ndv - i - 1) * sizeof *m);
	done(dev_save(m, ndv - 1, 1));
	crypto_wipe(m, ND * sizeof *m);
	free(m);
}
static int lists(void) { char f[256]; for (int i = 1; i <= BAKS; i++) { bak(f, i); if (!access(f, F_OK)) return 1; } snprintf(f, sizeof f, "%s" DEVS, ROOT); return !access(f, F_OK); }
static long bak_time(int i) { char f[256]; struct stat s; bak(f, i); return stat(f, &s) ? 0 : (long)s.st_mtime; }
static void api_baks(void) {
	struct Dev *m = calloc(ND, sizeof *m);
	int c = 0;
	P("{\"bad\":%d,\"b\":[", dbad);
	for (int i = 1; m && i <= BAKS; i++) {
		long t = bak_time(i);
		char p[64];
		snprintf(p, sizeof p, DEVS ".bak%d", i);
		if (t) P("%s{\"i\":%d,\"t\":%ld,\"n\":%d}", c++ ? "," : "", i, t, dev_read(p, m)); /* n < 0: cannot be opened */
	}
	P("]}");
	if (m) crypto_wipe(m, ND * sizeof *m);
	free(m);
}
static void do_restore(int i, int t) { /* t: its time, in case the backups have moved on since the page was loaded */
	struct Dev *m = calloc(ND, sizeof *m);
	char p[64];
	int n = SHUT;
	snprintf(p, sizeof p, DEVS ".bak%d", i);
	if (!m || i < 1 || i > BAKS || bak_time(i) != t) done("The backups have changed in the meantime. Look at the list again.");
	else if ((n = dev_read(p, m)) < 0) done("This backup cannot be opened. It is damaged or was made with another key.");
	else { note("restoring a backup of the device list"); done(dev_save(m, n, 1)); }
	if (m) crypto_wipe(m, ND * sizeof *m);
	free(m);
}

/* ---------- login ---------- */
static char sess[33]; /* the session key lives in memory only */
static int new_sess(void) {
	u8 b[16];
	if (rnd(b, 16)) return -1;
	for (int i = 0; i < 16; i++) snprintf(sess + 2 * i, 3, "%02x", b[i]);
	return 0;
}
static int same(const char *a, size_t n, const char *b) { /* constant-time comparison */
	size_t m = strlen(b);
	u8 d = n != m;
	for (size_t i = 0; i < n; i++) d |= a[i] ^ b[m ? i % m : 0];
	return !d;
}
static int logged(const char *r) {
	const char *c = strcasestr(r, "\r\ncookie:");
	if (!c) return 0;
	c += 9;
	for (const char *e = c + strcspn(c, "\r"); c < e; c++)
		if ((*c == ' ' || *c == ';' || *c == ':') && !strncmp(c + 1, "gw=", 3) && same(c + 4, strcspn(c + 4, "; \r"), sess)) return 1;
	return 0;
}
enum { PWMAX = 126 };
static char peer[16]; /* who is asking */
static int pw_of(const char *r, const char *h, char *d) { /* a password from a header, %XX-encoded; its length or -1 */
	int n = 0;
	const char *p = strcasestr(r, h);
	if (!p) return -1;
	for (p += strlen(h), p += strspn(p, " "); *p && *p != '\r'; p++) {
		if (n == PWMAX) return -1;
		if (*p == '%' && hx(p + 1) >= 0) { d[n++] = hx(p + 1); p += 2; }
		else d[n++] = *p;
	}
	return n;
}
static int strong(const char *d, int n) { int k = 0; for (int i = 0; i < n; i++) k += (d[i] & 0xC0) != 0x80; return k >= 10; }
static int login(const char *r, int what) { /* 0: log in, 1: first password, 2: change it. Returns 1 if this browser may stay */
	static long bad;
	char a[PWMAX], b[PWMAX];
	long w = now() - bad;
	int n, m = 0;
	const char *e = 0;
	if (bad && w >= 0 && w < 2) { done("Wait two seconds and try again."); return 0; }
	vault();
	n = pw_of(r, "\r\nx-pw:", a);
	if (vst == BROKEN) e = vwhy;
	else if (what == 1) {
		if (vst != FRESH) e = "There is a password already. Log in with it.";
		else if (n < 0 || !strong(a, n)) e = "The password has to be at least 10 characters long.";
		else {
			if (!unlocked && rnd(dk, 32)) e = "There is no source of random numbers.";
			else if (!(e = seal_make(a, n))) { if (!unlocked) { unlocked = 1; dev_load(); } }
			else if (!unlocked) crypto_wipe(dk, 32);
		}
	} else if (vst == FRESH) e = "There is no password yet. Reload the page to choose one.";
	else if (what == 2 && ((m = pw_of(r, "\r\nx-new:", b)) < 0 || !strong(b, m))) e = "The new password has to be at least 10 characters long.";
	else if (n < 0) e = "Wrong password.";
	else if (!(e = check(a, n)) && what == 2) e = seal_make(b, m);
	static const char *did[] = {"login", "first password chosen", "password changed"};
	if (e && !strcmp(e, "Wrong password.")) { bad = now(); note("wrong password from %s", peer); }
	if (!e) note("%s from %s", did[what], peer);
	if (!e && what && new_sess()) exit(1); /* a new password logs out every other browser */
	crypto_wipe(a, sizeof a); crypto_wipe(b, sizeof b);
	done(e);
	return !e;
}
static void api_state(void) { /* the only thing told without a login */
	if (vst != READY) vault();
	P("{\"new\":%d,\"r\":", vst == FRESH); J(vst == BROKEN ? vwhy : ""); P("}");
}

/* ---------- HTTP ---------- */
static void reply(int fd, const char *st, const char *ty, const char *ex, const void *b, size_t n) {
	char h[600];
	int k = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nCache-Control: no-store\r\n%s\r\n", st, ty, (unsigned)n, ex);
	send(fd, h, k, MSG_NOSIGNAL | MSG_MORE);
	for (const char *p = b; n;) { ssize_t r = send(fd, p, n, MSG_NOSIGNAL); if (r <= 0) break; p += r; n -= r; }
}
static int qint(const char *u, const char *k) {
	const char *p = strchr(u, '?');
	size_t n = strlen(k);
	for (; p && *p; p = strchr(p + 1, '&')) if (!strncmp(p + 1, k, n) && p[1 + n] == '=' && isdigit((u8)p[2 + n])) return atoi(p + 2 + n);
	return -1;
}
static int qis(const char *u, const char *k, const char *v) { /* is parameter k missing or equal to v? */
	const char *p = strchr(u, '?');
	size_t n = strlen(k), l = strlen(v);
	for (; p && *p; p = strchr(p + 1, '&')) if (!strncmp(p + 1, k, n) && p[1 + n] == '=') return strcspn(p + 2 + n, "&") == l && !strncmp(p + 2 + n, v, l);
	return 1;
}
static void serve(int fd, char *r) {
	char me[8], u[128];
	struct timeval tv = {4, 0};
	struct sockaddr_in who = {0};
	socklen_t wl = sizeof who;
	getpeername(fd, (void *)&who, &wl);
	snprintf(peer, sizeof peer, "%s", inet_ntoa(who.sin_addr));
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
	char *end = strstr(r, "\r\n\r\n");
	if (!end) return;
	end[2] = 0; /* only headers count: "X-Gw: 1" in the body is not valid */
	word_to(word_to(r, me, sizeof me), u, sizeof u);
	if (!*u) return;
	/* reachable by IP address only (against DNS rebinding) */
	char *h = strcasestr(r, "\r\nhost:");
	if (h) {
		h += 7; h += strspn(h, " ");
		int l = strcspn(h, "\r\n"), good = (int)strspn(h, "0123456789.:") == l || (!strncmp(h, "localhost", 9) && (l == 9 || h[9] == ':'));
		if (!good) { reply(fd, "403 Forbidden", "text/plain; charset=utf-8", "", "Open this page by its IP address.", strlen("Open this page by its IP address.")); return; }
	}
	int post = !strcmp(me, "POST");
	if (!post && strcmp(me, "GET")) { reply(fd, "405 Method Not Allowed", "text/plain", "", "", 0); return; }
	if (!post && (!strcmp(u, "/") || !strncmp(u, "/?", 2))) {
		reply(fd, "200 OK", "text/html; charset=utf-8", "Content-Encoding: gzip\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self'\r\n", PAGE, sizeof PAGE);
		return;
	}
	on = 0; out[0] = 0;
	char path[64];
	snprintf(path, sizeof path, "%.*s", (int)strcspn(u, "?"), u);
	snprintf(sh->what, sizeof sh->what, "%s", path); /* for the crash report */
	sh->beat = mono();
	int v = qint(u, "v"), boot = 0;
	raw = qint(u, "t") == 1;
	char ck[120] = "";
	if (post) {
		if (!strcasestr(r, "\r\nx-gw: 1\r\n")) { reply(fd, "403 Forbidden", "text/plain", "", "", 0); return; } /* cannot be called from another site */
		int what = !strcmp(path, "/do/login") ? 0 : !strcmp(path, "/do/setup") ? 1 : !strcmp(path, "/do/pass") && logged(r) ? 2 : -1;
		if (what >= 0) {
			if (login(r, what)) snprintf(ck, sizeof ck, "Set-Cookie: gw=%s; Path=/; Max-Age=2592000; HttpOnly; SameSite=Strict\r\n", sess);
			reply(fd, "200 OK", "application/json; charset=utf-8", ck, out, on);
			return;
		}
	}
	if (!post && !strcmp(path, "/a/state")) { api_state(); reply(fd, "200 OK", "application/json; charset=utf-8", "", out, on); return; }
	if (!logged(r)) { reply(fd, "401 Unauthorized", "text/plain", "", "", 0); return; } /* everything below requires login */
	int known = v >= 0 && v <= hdn && qis(u, "d", hd[v].did); /* the same for the devices in the history */
	int mine = v < 0 || v >= ndv || qis(u, "d", dv[v].id); /* the list may have changed since the page was loaded */
	if (post) {
		if (!strcmp(path, "/do/logout") && v == 2) { /* only this browser: it drops its cookie, the others stay */
			reply(fd, "200 OK", "application/json; charset=utf-8", "Set-Cookie: gw=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict\r\n", "{\"ok\":1,\"r\":\"\"}", 15);
			return;
		}
		if (!strcmp(path, "/do/logout")) { if (new_sess()) exit(1); lock(); note("every browser logged out from %s", peer); done(0); } /* and forgets the tokens */
		else if (!strcmp(path, "/do/restart")) { if (svc) { note("restart asked for from %s", peer); quit = AGAIN; } done(svc ? 0 : "It can only restart itself when it runs as a service: gwinfo -d"); }
		else if (!strcmp(path, "/do/layout")) do_layout(fd, r, end + 4);
		else if (!strcmp(path, "/do/devs")) do_devs(fd, r, end + 4, v == 1);
		else if (!strcmp(path, "/do/history")) done(hist_set(v, qint(u, "x")));
		else if (!strcmp(path, "/do/histdel")) done(hist_clear());
		else if (!strcmp(path, "/do/restore")) do_restore(v, qint(u, "t"));
		else if (!mine) done("The device list has changed. Reload the page.");
		else if (!strcmp(path, "/do/devdel")) do_devdel(v);
		else if (!strcmp(path, "/do/dev")) do_dev(v, qint(u, "p"), qint(u, "x"));
		else if (!strncmp(path, "/do/", 4)) { act(path + 4, v); boot = !strcmp(path, "/do/reboot") && v == 1; }
	} else if (!strcmp(path, "/a/live")) api_live(v);
	else if (!strcmp(path, "/a/sys")) api_sys();
	else if (!strcmp(path, "/a/wifi")) api_wifi();
	else if (!strcmp(path, "/a/procs")) api_procs();
	else if (!strcmp(path, "/a/zb")) api_zb();
	else if (!strcmp(path, "/a/ble")) api_ble();
	else if (!strcmp(path, "/a/layout")) api_layout();
	else if (!strcmp(path, "/a/bt")) api_bt();
	else if (!strcmp(path, "/a/history")) api_history();
	else if (!strcmp(path, "/a/hist") && known) api_hist(v, qint(u, "f"), qint(u, "w"), qint(u, "n"));
	else if (!strcmp(path, "/a/events") && (v < 0 || known)) api_events(qint(u, "f"), v, qint(u, "k"), qint(u, "b"));
	else if (!strcmp(path, "/a/rec")) api_rec(v, qint(u, "f"));
	else if (!strcmp(path, "/a/devs")) api_devs();
	else if (!strcmp(path, "/a/baks")) api_baks();
	else if (!strcmp(path, "/a/dev") && mine) api_dev(v, qint(u, "f") == 1);
	else if (!strcmp(path, "/a/ctl")) api_ctl();
	else if (!strcmp(path, "/a/hw")) api_hw();
	else if (!strcmp(path, "/a/walk")) api_walk();
	else if (!strcmp(path, "/a/sniff")) api_sniff();
	else if (!strcmp(path, "/a/methods")) api_methods();
	else if (!strcmp(path, "/a/ask") && v >= 0 && v < NQ) emit(hub(Q[v].to, Q[v].m, Q[v].p));
	else if (!strcmp(path, "/a/probe") && v >= 1 && v <= 20) api_probe(v);
	else if (!strcmp(path, "/a/lan")) api_lan();
	else if (!strcmp(path, "/a/aps")) api_aps();
	else if (!strcmp(path, "/a/link")) api_link();
	else if (!strcmp(path, "/a/radio")) api_radio(v);
	else if (!strcmp(path, "/a/log") && (v == 0 || v == 1)) api_log(v);
	else if (!strcmp(path, "/a/log") && v == 2) { char b[12000]; int n = log_tail(b, sizeof b); P("{\"ok\":%d,\"r\":", n >= 0); J(b); P("}"); }
	if (on) reply(fd, "200 OK", "application/json; charset=utf-8", "", out, on);
	else reply(fd, "404 Not Found", "text/plain", "", "", 0);
	if (boot) { hist_flush(); note("restarting the gateway, asked for from %s", peer); shutdown(fd, SHUT_WR); usleep(300000); char b[8], *a[] = {"reboot", 0}; if (!*ROOT) run(a, b, sizeof b, 3000); }
}

#define NC 6
static struct { int fd, n; long t; char b[4096]; } cl[NC];

static const char HELP[] = "gwinfo " VERSION ", web page for the Xiaomi mgl03 gateway\n\n"
	"  gwinfo            run in the terminal, Ctrl+C stops it\n"
	"  gwinfo -d         run as a service, log: " LOGFILE "\n"
	"  gwinfo --status   is it running? (0 yes, 3 no)\n"
	"  gwinfo --stop     stop it\n"
	"  gwinfo --restart  stop it and run as a service, for example after an update\n"
	"  gwinfo -v         version\n\n"
	"  -p PORT           web port, 8090 if not given\n"
	"  -i INTERFACE      Wi-Fi interface, wlan0 if not given\n";
int main(int ac, char **av) {
	int port = 8090, o, what = 0;
	static const struct option lo[] = {{"version", 0, 0, 'v'}, {"help", 0, 0, 'h'}, {"status", 0, 0, 'S'}, {"stop", 0, 0, 'T'}, {"restart", 0, 0, 'R'}, {0}};
	while ((o = getopt_long(ac, av, "dvhp:r:i:q:m:c:", lo, 0)) != -1) switch (o) { /* r, q, m, c: for the tests */
		case 'v': puts("gwinfo " VERSION); return 0;
		case 'h': fputs(HELP, stdout); return 0;
		case 'd': case 'S': case 'T': case 'R': what = o; break;
		case 'p': port = atoi(optarg); break;
		case 'r': ROOT = optarg; break;
		case 'i': IFACE = optarg; break;
		case 'q': MQPORT = atoi(optarg); break;
		case 'm': MIPORT = atoi(optarg); break;
		case 'c': CLOUDPORT = atoi(optarg); break;
		default: fputs(HELP, stderr); return 2;
	}
	if (optind < ac) { fputs(HELP, stderr); return 2; }
	if (what == 'S') return status();
	if (what == 'T') return stop();
	if (what == 'R') stop();
	if (what) service();
	else if (!claim()) { fputs("gwinfo is already running. Stop it with: gwinfo --stop\n", stderr); return 1; }
	sigset_t idle;
	signals(&idle);
	started = mono();
	int s = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0), one = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port)};
	if (bind(s, (void *)&a, sizeof a) || listen(s, 8)) {
		snprintf(sh->err, sizeof sh->err, "port %d cannot be used: %s", port, strerror(errno));
		if (!svc) note("%s", sh->err);
		return 1;
	}
	if (new_sess()) { snprintf(sh->err, sizeof sh->err, "there is no source of random numbers"); if (!svc) note("%s", sh->err); return 1; }
	vault();
	note("gwinfo " VERSION " started on port %d%s%s", port, vst == BROKEN ? ". " : "", vst == BROKEN ? vwhy : "");
	bt_back();
	hist_load();
	zb_back();
	bt_open();
	if (bl < 0) note("cannot listen to the Bluetooth readings");
	for (int i = 0; i < NC; i++) cl[i].fd = -1;
	sh->state = 1;
	while (!quit) {
		struct pollfd f[3 + NC];
		sh->beat = mono();
		*sh->what = 0;
		mq_tick();
		if (zbnew && mono() - zbkept >= 20) zb_keep();
		hist_tick();
		int busy = 0;
		f[0] = (struct pollfd){s, POLLIN, 0};
		f[1] = (struct pollfd){mq, POLLIN, 0};
		for (int i = 0; i < NC; i++) { f[2 + i] = (struct pollfd){cl[i].fd, POLLIN, 0}; busy |= cl[i].fd >= 0; }
		f[2 + NC] = (struct pollfd){bl, POLLIN, 0};
		int w = busy ? 2000 : mq < 0 || sniff ? 5000 : 30000;
		if (ppoll(f, 3 + NC, &(struct timespec){w / 1000, 0}, &idle) < 0) continue;
		if (bl >= 0 && f[2 + NC].revents) bt_read();
		if (mq >= 0 && f[1].fd == mq && f[1].revents) mq_read();
		for (int i = 0; i < NC; i++) {
			if (cl[i].fd < 0) continue;
			int end = now() - cl[i].t > 10;
			if (f[2 + i].fd == cl[i].fd && f[2 + i].revents) {
				int r = recv(cl[i].fd, cl[i].b + cl[i].n, sizeof cl[i].b - 1 - cl[i].n, 0);
				if (r <= 0) end = r == 0 || errno != EAGAIN;
				else {
					cl[i].n += r; cl[i].b[cl[i].n] = 0;
					if (strstr(cl[i].b, "\r\n\r\n")) { serve(cl[i].fd, cl[i].b); crypto_wipe(cl[i].b, sizeof cl[i].b); end = 1; }
					else if (cl[i].n >= (int)sizeof cl[i].b - 1) end = 1;
				}
			}
			if (end) { close(cl[i].fd); cl[i].fd = -1; }
		}
		if (f[0].revents) {
			int slot = -1, old = 0;
			for (int i = 0; i < NC; i++) { if (cl[i].fd < 0) slot = i; if (cl[i].t < cl[old].t) old = i; }
			if (slot < 0) { close(cl[old].fd); slot = old; } /* replaces the oldest idle connection */
			int c = accept4(s, 0, 0, SOCK_NONBLOCK | SOCK_CLOEXEC);
			cl[slot].fd = c; cl[slot].n = 0; cl[slot].t = now();
		}
	}
	if (zbnew) zb_keep();
	if (quit == 1) hist_add(0, H_STOP, 0, 0);
	hist_flush();
	if (!svc) note("stopped");
	log_flush();
	lock();
	return quit == AGAIN ? AGAIN : 0;
}
