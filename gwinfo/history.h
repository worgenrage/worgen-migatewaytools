/* History: readings and events as 8-byte records, collected in memory and written to flash once an hour.
 * All records form one long list; the place of a record in it never changes. File N of the folder holds records N * CHUNK to (N + 1) * CHUNK - 1,
 * and when the limit is reached the oldest file goes. What is not written yet is copied to /tmp, so only a power cut loses it. */
#define HDIR OWNDIR "/history"
#define HINDEX HDIR "/devices" /* one device ID per line; records name a device by its line number, 0 is the gateway */
#define HCONF OWNDIR "/gwinfo.history"
#define HTMP "/tmp/gwinfo.hist"
#ifndef HFLUSH
#define HFLUSH 3600
#endif
#ifndef HTICK
#define HTICK 60 /* s between looking for Wi-Fi drops and silent devices */
#endif
enum { CHUNK = 32768, HN = 2048, HD = 200, CLOCK0 = 1767225600 }; /* CLOCK0: an earlier date means that the clock has not been set since the boot */
enum { H_TEMP = 1, H_HUM, H_BAT, H_SIG, H_PRESS = 16, H_STATE, H_OUT, H_BOOT = 32, H_START, H_STOP, H_MQOFF, H_MQON, H_WIFI, H_SILENT, H_HEARD, H_NEW,
	H_SWITCH = 48, H_BRIGHT, H_CT, H_COLOUR, H_MODE, H_NIGHT, H_ARM }; /* stored on flash, so never renumber them */
static struct Rec { u32 t; u8 dev, type; int16_t v; } hp[HN]; /* not written yet; a t below CLOCK0 is uptime, turned into a date as soon as there is one */
static int hn, hnew, hdn, hconf = 15, hmb = 5; /* hconf: what is stored, bits: 1 climate, 2 battery and signal, 4 events of devices, 8 gateway and actions */
static u32 hfirst, hend; /* number of the oldest file; place of the next record to be written */
static long hkept, hflushed;
static struct { char did[40]; u32 last, types; long at[4]; u8 quiet; } hd[HD + 1]; /* types: bit per measured quantity, bit 4: events; at: when it was last stored */

static int clock_ok(void) { return now() >= CLOCK0; }
static int hist_kind(int t) { return t <= H_HUM ? 1 : t <= H_SIG ? 2 : t <= H_OUT ? 4 : 8; }
static void hist_path(char *f, u32 c) { snprintf(f, 256, "%s" HDIR "/%05u", ROOT, (unsigned)c); }
static void hist_know(const struct Rec *r) { /* what the list of devices tells */
	if (r->t > hd[r->dev].last && r->t >= CLOCK0) hd[r->dev].last = r->t;
	hd[r->dev].types |= 1u << (r->type <= H_SIG ? r->type - 1 : 4);
	if (r->type == H_SILENT || r->type == H_HEARD) hd[r->dev].quiet = r->type == H_SILENT;
}
static void hist_dates(void) {
	if (clock_ok()) for (int i = 0; i < hn; i++) if (hp[i].t < CLOCK0) { hp[i].t = now() - (mono() - (long)hp[i].t); hist_know(&hp[i]); }
}
static void hist_add(int dev, int type, int v, long at) { /* at: mono() of the event, 0 = now */
	long m = mono();
	if (!(hconf & hist_kind(type))) return;
	if (hn == HN) memmove(hp, hp + 1, --hn * sizeof *hp); /* nothing could be written for long: the oldest goes */
	if (!at) at = m;
	if (at < 1) at = 1;
	hp[hn] = (struct Rec){clock_ok() ? now() - (m - at) : at, dev, type, v};
	hist_know(&hp[hn++]);
	hnew = 1;
}
static int hist_find(const char *d, int n) {
	for (int i = 1; i <= hdn; i++) if (!strncmp(hd[i].did, d, n) && !hd[i].did[n]) return i;
	return 0;
}
static int hist_dirs(void) { char f[256]; snprintf(f, sizeof f, "%s" OWNDIR, ROOT); mkdir(f, 0700); snprintf(f, sizeof f, "%s" HDIR, ROOT); return !mkdir(f, 0700) || errno == EEXIST; }
static int hist_dev(const char *d, int n, int tell) { /* number of a device; a new one is written down at once. 0: cannot be stored */
	int i = hist_find(d, n);
	if (i || !hconf) return i;
	if (hdn == HD || n < 1 || n >= (int)sizeof hd[0].did || (n == 6 && !memcmp(d, "lumi.0", 6))) return 0; /* lumi.0 is the gateway itself */
	for (i = 0; i < n; i++) if (!isalnum((u8)d[i]) && !strchr("._-", d[i])) return 0;
	char *b = malloc((HD + 1) * sizeof hd[0].did);
	int k = 0;
	memset(&hd[hdn + 1], 0, sizeof *hd);
	memcpy(hd[hdn + 1].did, d, n);
	for (i = 1; b && i <= hdn + 1; i++) k += sprintf(b + k, "%s\n", hd[i].did);
	i = b && hist_dirs() && stage(HINDEX, b, k) && commit(HINDEX);
	free(b);
	if (!i) { note("the history cannot be written"); return 0; }
	hdn++;
	if (tell) hist_add(hdn, H_NEW, 0, 0);
	return hdn;
}
static int hist_heard(const char *d, int n) { /* a sign of life from a sensor or button */
	int i = hist_dev(d, n, 1);
	if (i && hd[i].quiet) { hd[i].quiet = 0; hist_add(i, H_HEARD, 0, 0); }
	return i;
}
static void hist_val(const char *d, int n, int type, int v) { /* a measured value; battery and signal change slowly, so they are stored a few times a day */
	int i = hist_heard(d, n);
	long *at = &hd[i].at[type - 1];
	if (!i || (*at && mono() - *at < (type <= H_HUM ? 55 : 10800))) return;
	*at = mono() + 1;
	hist_add(i, type, v, 0);
}
static void hist_keep(void) { hnew = 0; hkept = mono(); keep(HTMP, hp, hn * sizeof *hp); } /* an empty file says that the gateway has not been restarted since */

static long hist_used(void) { return ((long)hend - (long)hfirst * CHUNK) * (long)sizeof *hp; }
static void hist_trim(void) {
	char f[256];
	while (hist_used() > hmb * 1048576L && hend / CHUNK > hfirst) { hist_path(f, hfirst++); unlink(f); }
}
static void hist_flush(void) {
	char f[256];
	struct statvfs s;
	int k = 0;
	hflushed = mono();
	hist_dates();
	if (!hn || !clock_ok()) return;
	snprintf(f, sizeof f, "%s/data", ROOT);
	if (!statvfs(f, &s) && (unsigned long long)s.f_bavail * s.f_frsize < 3 << 20) { note("less than 3 MB is free, so the history is not written"); return; } /* the stock programs need it more */
	if (hist_dirs()) while (k < hn) {
		u32 at = hend % CHUNK;
		int m = hn - k < (int)(CHUNK - at) ? hn - k : (int)(CHUNK - at), ok;
		hist_path(f, hend / CHUNK);
		int o = open(f, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
		if (o < 0) break;
		ok = pwrite(o, hp + k, m * sizeof *hp, at * sizeof *hp) == (ssize_t)(m * sizeof *hp) && !fsync(o);
		if (!ok && ftruncate(o, at * sizeof *hp)) {} /* the next try starts at the same place */
		close(o);
		if (!ok) break;
		hend += m; k += m;
	}
	if (k < hn) note("the history cannot be written");
	memmove(hp, hp + k, (hn - k) * sizeof *hp);
	hn -= k;
	hist_keep();
	hist_trim();
}

/* ---------- reading ---------- */
static u32 hist_first(u32 c) { /* time of the first record of a file */
	char f[256];
	struct Rec r = {0};
	hist_path(f, c);
	int o = open(f, O_RDONLY | O_CLOEXEC);
	if (o >= 0) { if (pread(o, &r, sizeof r, 0) != sizeof r) r.t = 0; close(o); }
	return r.t;
}
/* every record from place pos on that may be as new as t, oldest first, until cb returns 1 */
static void hist_scan(u32 pos, u32 t, int (*cb)(const struct Rec *, u32, void *), void *u) {
	static struct Rec b[1024];
	char f[256];
	hist_dates();
	if (pos < hfirst * CHUNK) pos = hfirst * CHUNK;
	while (pos < hend) {
		u32 c = pos / CHUNK, e = (c + 1) * CHUNK, n;
		sh->beat = mono();
		if (e < hend && (n = hist_first(c + 1)) && n + 86400 < t) { pos = e; continue; } /* a day to spare, because the clock may have been corrected */
		if (e > hend) e = hend;
		hist_path(f, c);
		int o = open(f, O_RDONLY | O_CLOEXEC), r;
		while (o >= 0 && pos < e && (r = pread(o, b, sizeof b, pos % CHUNK * sizeof *b) / (int)sizeof *b) > 0)
			for (int i = 0; i < r && pos < e; i++, pos++) if (b[i].t >= CLOCK0 && b[i].type && b[i].dev <= hdn && cb(&b[i], pos, u)) { close(o); return; }
		if (o >= 0) close(o);
		pos = e; /* a damaged file is skipped */
	}
	for (u32 i = pos - hend; i < (u32)hn; i++) if (hp[i].t >= CLOCK0 && cb(&hp[i], hend + i, u)) return;
}
static int know_cb(const struct Rec *r, u32 pos, void *u) { (void)pos; (void)u; hist_know(r); return 0; }
static void hist_load(void) {
	char f[256], *b = malloc((HD + 1) * sizeof hd[0].did);
	u32 lo = ~0u, hi = 0;
	struct stat s;
	if (rd(HCONF, f, sizeof f) > 0) { int w = atoi(f), m = (int)field(f, " "); if (w >= 0 && w < 16 && m > 0 && m <= 20) { hconf = w; hmb = m; } }
	if (b && rd(HINDEX, b, (HD + 1) * sizeof hd[0].did) > 0) for (const char *p = b; *p && hdn < HD; p += strcspn(p, "\n"), p += *p == '\n') snprintf(hd[++hdn].did, sizeof hd[0].did, "%.*s", (int)strcspn(p, "\n"), p);
	free(b);
	snprintf(f, sizeof f, "%s" HDIR, ROOT);
	DIR *d = opendir(f);
	for (struct dirent *e; d && (e = readdir(d));) if (strlen(e->d_name) == 5 && strspn(e->d_name, "0123456789") == 5) { u32 c = atoi(e->d_name); if (c < lo) lo = c; if (c > hi) hi = c; }
	if (d) closedir(d);
	if (lo <= hi) { hist_path(f, hi); hfirst = lo; hend = hi * CHUNK + (stat(f, &s) ? 0 : s.st_size >= CHUNK * (long)sizeof *hp ? CHUNK : s.st_size / (long)sizeof *hp); }
	hist_scan(0, 0, know_cb, 0);
	struct Rec *r = malloc(sizeof hp + 2);
	int n = r ? rd(HTMP, (char *)r, sizeof hp + 2) : -1;
	for (int i = 0; i < n / (int)sizeof *r; i++) if (r[i].dev <= hdn && r[i].type) { hp[hn] = r[i]; hist_know(&hp[hn++]); }
	free(r);
	if (n < 0 && (hend || mono() < 600)) hist_add(0, H_BOOT, 0, 1); /* nothing in /tmp: the gateway has been restarted */
	hist_add(0, H_START, sh->how, 0);
	hflushed = mono();
	hist_keep();
}

/* Wi-Fi drops from the kernel log; its lines carry the uptime */
static void hist_wifi(void) {
	enum { SZ = 65536 };
	static double seen = -1, lost;
	char *b = malloc(SZ), f[256];
	int n = -1;
	if (!b) return;
	if (!*ROOT) n = klogctl(3, b, SZ - 1); /* 3: read all, does not clear */
	else { snprintf(f, sizeof f, "%s/kmsg", ROOT); int o = open(f, O_RDONLY | O_CLOEXEC); if (o >= 0) { n = read(o, b, SZ - 1); close(o); } }
	if (n > 0) {
		double top = seen < 0 ? mono() : seen; /* what was there before we started is left out */
		b[n] = 0;
		for (char *p = b, *e; *p; p = e) {
			e = p + strcspn(p, "\n");
			if (*e) *e++ = 0;
			char *q = strchr(p, '[');
			double t = q && q - p < 5 ? strtod(q + 1, 0) : 0;
			if (t <= (seen < 0 ? top : seen)) continue;
			if (t > top) top = t;
			if (strstr(p, "ed by AP") || strstr(p, "Roaming...")) { if (!lost) lost = t; }
			else if (lost && (strstr(p, "add_key]") || strstr(p, "Associate to AP successfully"))) { int s = (int)(t - lost + .5); hist_add(0, H_WIFI, s < 1 ? 1 : s > 32767 ? 32767 : s, (long)lost); lost = 0; }
		}
		seen = top;
	}
	free(b);
}

/* ---------- for the page ---------- */
struct Hq { u32 from, before, n; int dev, mask, w, nb; struct Hb { int sum, cnt; int16_t lo, hi; } *b; struct Rec r[100]; u32 at[100]; };
static int hist_group(int t) { return t <= H_OUT ? 1 : t <= H_NEW ? 2 : 4; }
static int chart_cb(const struct Rec *r, u32 pos, void *u) {
	struct Hq *q = u;
	int k = r->type <= H_SIG ? r->type - 1 : 4;
	if (r->t < q->from) return 0;
	if (((r->type == H_BOOT || r->type == H_START || r->type == H_STOP) && !r->dev) || ((r->type == H_SILENT || r->type == H_HEARD) && r->dev == q->dev)) { q->at[q->n % 100] = pos; q->r[q->n++ % 100] = *r; }
	u32 i = (r->t - q->from) / q->w;
	if (r->dev != q->dev || r->type > H_OUT || i >= (u32)q->nb || (k == 4 && (!(r->v & 255) || (r->type == H_PRESS && (r->v & 255) == 17)))) return 0; /* releasing a button is no press */
	struct Hb *b = &q->b[k * q->nb + i];
	if (!b->cnt || r->v < b->lo) b->lo = r->v;
	if (!b->cnt || r->v > b->hi) b->hi = r->v;
	b->sum += r->v; b->cnt++;
	return 0;
}
static int avg(int s, int n) { return (s + (s < 0 ? -n : n) / 2) / n; }
static void api_hist(int dev, int from, int w, int nb) { /* nb steps of w seconds: lowest, average and highest value, number of records */
	static const char *name[] = {"temp", "hum", "bat", "rssi", "ev"};
	struct Hq *q = dev >= 0 && dev <= hdn && from >= CLOCK0 && w >= 60 && w <= 86400 && nb > 0 && nb <= 240 ? calloc(1, sizeof *q) : 0;
	if (q) q->b = calloc(5 * nb, sizeof *q->b);
	if (!q || !q->b) { free(q); return; }
	q->from = from; q->dev = dev; q->w = w; q->nb = nb;
	hist_scan(0, from, chart_cb, q);
	P("{\"now\":%ld,\"s\":{", now());
	for (int k = 0, c = 0; k < 5; k++) {
		struct Hb *b = q->b + k * nb;
		long long sum = 0;
		int n = 0, lo = 32767, hi = -32768;
		for (int i = 0; i < nb; i++) if (b[i].cnt) { n += b[i].cnt; sum += b[i].sum; if (b[i].lo < lo) lo = b[i].lo; if (b[i].hi > hi) hi = b[i].hi; }
		if (!n) continue;
		P("%s\"%s\":{\"n\":%d,\"lo\":%d,\"avg\":%d,\"hi\":%d,\"b\":[", c++ ? "," : "", name[k], n, lo, (int)(sum / n), hi);
		for (int i = 0, d = 0; i < nb; i++) if (b[i].cnt) P("%s[%d,%d,%d,%d,%d]", d++ ? "," : "", i, b[i].lo, avg(b[i].sum, b[i].cnt), b[i].hi, b[i].cnt);
		P("]}");
	}
	P("},\"m\":[");
	for (u32 i = q->n > 100 ? q->n - 100 : 0, c = 0; i < q->n; i++) P("%s[%u,%d,%d]", c++ ? "," : "", (unsigned)q->r[i % 100].t, q->r[i % 100].type, q->r[i % 100].v);
	P("]}");
	free(q->b); free(q);
}
static int events_cb(const struct Rec *r, u32 pos, void *u) {
	struct Hq *q = u;
	if (pos >= q->before) return 1;
	if (r->t < q->from || r->type < H_PRESS || !(hist_group(r->type) & q->mask) || (q->dev >= 0 && r->dev != q->dev)) return 0;
	q->at[q->n % 100] = pos;
	q->r[q->n++ % 100] = *r;
	return 0;
}
static void api_events(int from, int dev, int mask, int before) { /* the newest 100 before that place, newest first */
	struct Hq *q = calloc(1, sizeof *q);
	if (!q) return;
	q->from = from < 0 ? 0 : from; q->dev = dev; q->mask = mask < 0 ? 7 : mask; q->before = before < 0 ? ~0u : (u32)before;
	hist_scan(0, q->from, events_cb, q);
	P("{\"more\":%d,\"e\":[", q->n > 100);
	for (u32 i = q->n, c = 0; i-- > (q->n > 100 ? q->n - 100 : 0);) { struct Rec *r = &q->r[i % 100]; P("%s[%u,%u,%d,%d,%d]", c++ ? "," : "", (unsigned)q->at[i % 100], (unsigned)r->t, r->dev, r->type, r->v); }
	P("]}");
	free(q);
}
static int rec_cb(const struct Rec *r, u32 pos, void *u) { /* stops when the answer is full or after a fair share of work */
	struct Hq *q = u;
	if (on > sizeof out - 200 || q->n++ > 60000) { q->before = pos; return 1; }
	if (r->t >= q->from) P("%s[%u,%d,%d,%d]", q->mask++ ? "," : "", (unsigned)r->t, r->dev, r->type, r->v);
	return 0;
}
static void api_rec(int pos, int from) { /* the records as they are; "next" is where to go on, -1 at the end */
	struct Hq *q = calloc(1, sizeof *q);
	if (!q) return;
	q->from = from < 0 ? 0 : from; q->before = ~0u;
	P("{\"end\":%u,\"first\":%u,\"r\":[", (unsigned)(hend + hn), (unsigned)(hfirst * CHUNK));
	hist_scan(pos < 0 ? 0 : pos, q->from, rec_cb, q);
	P("],\"next\":%ld}", q->before == ~0u ? -1L : (long)q->before);
	free(q);
}
static int first_cb(const struct Rec *r, u32 pos, void *u) { (void)pos; *(u32 *)u = r->t; return 1; }
static void api_history(void) {
	u32 t = 0;
	hist_scan(0, 0, first_cb, &t);
	P("{\"on\":%d,\"mb\":%d,\"used\":%ld,\"n\":%u,\"from\":%u,\"d\":[", hconf, hmb, hist_used(), (unsigned)(hend - hfirst * CHUNK + hn), (unsigned)t);
	for (int i = 1; i <= hdn; i++) { P("%s[%d,", i > 1 ? "," : "", i); J(hd[i].did); P(",%u,%u]", (unsigned)hd[i].types, (unsigned)hd[i].last); }
	P("]}");
}
static const char *hist_set(int what, int mb) {
	char b[24];
	if (what < 0 || what > 15 || (mb != 1 && mb != 5 && mb != 10 && mb != 20)) return "unknown setting";
	int n = snprintf(b, sizeof b, "%d %d\n", what, mb);
	if (!stage(HCONF, b, n) || !commit(HCONF)) return "cannot write the file";
	hconf = what; hmb = mb;
	hist_trim();
	return 0;
}
static const char *hist_clear(void) {
	char f[256];
	int ok = 1;
	for (; hend && hfirst <= hend / CHUNK; hfirst++) { hist_path(f, hfirst); if (unlink(f) && errno != ENOENT) { ok = 0; break; } }
	if (!ok) return "cannot delete the files";
	snprintf(f, sizeof f, "%s" HINDEX, ROOT);
	unlink(f);
	hfirst = hend = hn = hdn = 0;
	memset(hd, 0, sizeof hd);
	hist_keep();
	return 0;
}
