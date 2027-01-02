/* Log, crash report and running as a service. Needs ROOT, OWNDIR, VERSION and rd().
 * With -d a small supervisor process starts the program itself, and starts it again if it crashes or hangs. It opens no port and reads no input. */
#include <sys/mman.h>
#include <sys/prctl.h>
#include <ucontext.h>

#define LOGFILE OWNDIR "/gwinfo.log" /* and gwinfo.log.1, the one before it */
#define LOCKFILE "/tmp/gwinfo.lock"
#ifndef HANG
#define HANG 120 /* s without a sign of life; the longest thing the program does takes about 20 */
#endif
enum { LOGMAX = 65536, HOURLY = 60, AGAIN = 42 }; /* bytes per file; messages per hour, because /data is flash; exit code that asks for a restart */
static int svc;
static volatile sig_atomic_t quit; /* 1: stop, AGAIN: restart */
static struct Shared { /* seen by both processes */
	volatile long beat;
	volatile int state; /* 0 starting, 1 running, 2 failed */
	int how; /* why it was started: 0 by the user or at boot, 1 after a fault, 2 asked for on the page */
	u32 rest;
	int sig;
	unsigned long pc, ra, at;
	char what[64], last[240], err[160];
} own, *sh = &own;

static long mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

/* ---------- log ---------- */
static void log_put(const char *m) {
	char b[400], f[256], o[256];
	struct tm t;
	struct stat s;
	time_t n = time(0);
	long up = mono() / 60; /* the clock may be wrong right after a boot, this is not */
	gmtime_r(&n, &t);
	int k = snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02dZ up %ldd%02ldh%02ldm %s\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, up / 1440, up / 60 % 24, up % 60, m);
	if (k >= (int)sizeof b) { k = sizeof b - 1; b[k - 1] = '\n'; }
	int fd = 2;
	if (svc) {
		snprintf(f, sizeof f, "%s" OWNDIR, ROOT);
		mkdir(f, 0700);
		snprintf(f, sizeof f, "%s" LOGFILE, ROOT);
		snprintf(o, sizeof o, "%s" LOGFILE ".1", ROOT);
		if (!stat(f, &s) && s.st_size + k > LOGMAX) rename(f, o);
		fd = open(f, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0600);
	}
	if (fd < 0) return;
	if (write(fd, b, k) != k) {} /* nowhere to report it */
	if (fd != 2) close(fd);
}
static u32 again; /* how many times the last message was repeated */
static void log_flush(void) {
	char m[64];
	if (!again) return;
	snprintf(m, sizeof m, "(the same %u more times)", (unsigned)again);
	again = 0;
	log_put(m);
}
/* never a password, a token, a device name or a reading */
static void note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void note(const char *fmt, ...) {
	static char last[300];
	static long t, hour;
	static int n;
	char m[300];
	va_list a;
	va_start(a, fmt);
	vsnprintf(m, sizeof m, fmt, a);
	va_end(a);
	for (char *p = m; *p; p++) if ((u8)*p < 32 || *p == 127) *p = ' ';
	if (!strcmp(m, last) && mono() - t < 3600) { again++; return; }
	if (!hour || mono() - hour >= 3600) { hour = mono(); n = 0; }
	if (++n > HOURLY) { if (n == HOURLY + 1) log_put("too many messages, the rest of this hour is left out"); return; }
	log_flush();
	strcpy(last, m);
	t = mono();
	log_put(m);
}

/* ---------- crash ---------- */
static void crash_text(char *b, int n) {
	snprintf(b, n, "crashed: %s at 0x%lx, called from 0x%lx, address 0x%lx%s%s", strsignal(sh->sig), sh->pc, sh->ra, sh->at, *sh->what ? ", while serving " : "", sh->what);
}
static void crash(int s, siginfo_t *i, void *u) { /* leaves the details for the supervisor, then dies of the same signal */
	sh->sig = s;
	sh->at = s == SIGABRT ? 0 : (unsigned long)i->si_addr;
#ifdef __mips__
	sh->pc = ((ucontext_t *)u)->uc_mcontext.pc; /* gwinfo.map tells which function this is */
	sh->ra = ((ucontext_t *)u)->uc_mcontext.gregs[31];
#else
	(void)u;
#endif
	if (!svc) { char b[240]; crash_text(b, sizeof b); log_put(b); }
	raise(s);
}
static void on_quit(int s) { (void)s; quit = 1; }
static void signals(sigset_t *run) { /* run: the mask to wait with; SIGTERM and SIGINT only arrive there */
	static char st[16384];
	static const int bad[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT, SIGSYS};
	sigaltstack(&(stack_t){.ss_sp = st, .ss_size = sizeof st}, 0);
	struct sigaction a = {.sa_sigaction = crash, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND}, q = {.sa_handler = on_quit};
	for (u32 i = 0; i < sizeof bad / sizeof *bad; i++) sigaction(bad[i], &a, 0);
	sigaction(SIGTERM, &q, 0);
	sigaction(SIGINT, &q, 0);
	signal(SIGPIPE, SIG_IGN);
	sigset_t b;
	sigemptyset(run); sigemptyset(&b);
	sigaddset(&b, SIGTERM); sigaddset(&b, SIGINT);
	sigprocmask(SIG_SETMASK, &b, 0);
}

/* ---------- only one at a time ---------- */
static int claim(void) { /* the kernel drops the lock with the process, so nothing stale can stay behind. 0: another one is running */
	char f[256];
	snprintf(f, sizeof f, "%s" LOCKFILE, ROOT);
	int fd = open(f, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	struct flock l = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
	if (fd < 0) return 1; /* cannot tell */
	for (int i = 0; fcntl(fd, F_SETLK, &l); i++) { if (i == 30) return 0; usleep(100000); } /* the one before may be just stopping */
	int k = snprintf(f, sizeof f, "%s %s %ld\n", svc ? "service" : "terminal", VERSION, mono());
	return ftruncate(fd, 0) || write(fd, f, k) != k ? 1 : 1; /* the lock counts, not the text */
}
static int owner(char *txt, int n) { /* process number of the running one, or 0 */
	char f[256];
	snprintf(f, sizeof f, "%s" LOCKFILE, ROOT);
	int fd = open(f, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	struct flock l = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
	if (fd < 0) return 0;
	int p = fcntl(fd, F_GETLK, &l) || l.l_type == F_UNLCK ? 0 : l.l_pid;
	close(fd);
	if (txt) rd(LOCKFILE, txt, n);
	return p;
}
static int stop(void) {
	int p = owner(0, 0);
	if (!p) { puts("gwinfo is not running."); return 1; }
	kill(p, SIGTERM);
	for (int i = 0; owner(0, 0) == p; i++) { if (i == 100) kill(p, SIGKILL); if (i == 120) { puts("gwinfo cannot be stopped."); return 1; } usleep(100000); }
	puts("gwinfo stopped.");
	return 0;
}
static int log_tail(char *b, int n) { /* the end of the log, whole lines only */
	char f[256];
	snprintf(f, sizeof f, "%s" LOGFILE, ROOT);
	int fd = open(f, O_RDONLY | O_CLOEXEC | O_NOFOLLOW), k = -1;
	*b = 0;
	if (fd < 0) return -1;
	off_t e = lseek(fd, 0, SEEK_END), at = e > n - 1 ? e - (n - 1) : 0;
	k = pread(fd, b, n - 1, at);
	close(fd);
	if (k < 0) k = 0;
	b[k] = 0;
	char *q = at ? strchr(b, '\n') : 0;
	if (q) { k -= q + 1 - b; memmove(b, q + 1, k + 1); }
	return k;
}
static int status(void) {
	char t[64], b[700], ver[24] = "?";
	int p = owner(t, sizeof t);
	if (!p) { puts("gwinfo is not running."); return 3; }
	char *v = strchr(t, ' '), *s = v ? strchr(v + 1, ' ') : 0;
	if (s) { snprintf(ver, sizeof ver, "%.*s", (int)(s - v - 1), v + 1); }
	long m = s ? (mono() - atol(s)) / 60 : 0;
	int serv = !strncmp(t, "service", 7);
	printf("gwinfo %s is running %s, process %d, for %ld days %ld h %ld min.\n", ver, serv ? "as a service" : "in a terminal", p, m / 1440, m / 60 % 24, m % 60);
	if (serv && log_tail(b, sizeof b) > 0) printf("Last lines of " LOGFILE ":\n%s", b);
	return 0;
}

/* ---------- supervisor ---------- */
static int told(int ms) { /* waits; 1: we have to stop */
	sigset_t s;
	sigemptyset(&s); sigaddset(&s, SIGTERM); sigaddset(&s, SIGINT);
	struct timespec w = {ms / 1000, ms % 1000 * 1000000L};
	return sigtimedwait(&s, 0, &w) > 0;
}
static void supervise(void) { /* returns only in the new process that does the work */
	sigset_t set;
	int delay = 1;
	sigemptyset(&set); sigaddset(&set, SIGTERM); sigaddset(&set, SIGINT); sigaddset(&set, SIGCHLD);
	sigprocmask(SIG_SETMASK, &set, 0);
	signal(SIGHUP, SIG_IGN);
	for (;;) {
		long t0 = mono(), hung = 0, end = 0;
		int st = 0, me = getpid();
		sh->beat = t0; sh->sig = 0; *sh->what = *sh->err = 0;
		pid_t c = fork();
		if (!c) {
			prctl(PR_SET_PDEATHSIG, SIGTERM); /* never outlives the supervisor */
			if (getppid() != me) _exit(0);
			return;
		}
		while (c > 0) {
			struct timespec w = {end || hung ? 1 : HANG > 20 ? 10 : 1, 0};
			int s = sigtimedwait(&set, 0, &w);
			if ((s == SIGTERM || s == SIGINT) && !end) { end = mono(); kill(c, SIGTERM); }
			if (waitpid(c, &st, WNOHANG) == c) break;
			if (end && mono() - end >= 6) kill(c, SIGKILL);
			if (!end && !hung && mono() - sh->beat > HANG) { hung = mono(); kill(c, SIGABRT); } /* so that it tells where it stands */
			else if (!end && hung && mono() - hung >= 3) kill(c, SIGKILL);
		}
		if (end || told(200)) { note("stopped"); log_flush(); _exit(0); }
		char r[240];
		if (c < 0) snprintf(r, sizeof r, "cannot start: %s", strerror(errno));
		else if (WIFEXITED(st) && WEXITSTATUS(st) == AGAIN) *r = 0;
		else if (*sh->err) snprintf(r, sizeof r, "%s", sh->err);
		else if (sh->sig) crash_text(r, sizeof r);
		else if (WIFSIGNALED(st)) snprintf(r, sizeof r, "killed: %s%s", strsignal(WTERMSIG(st)), WTERMSIG(st) == SIGKILL && !hung ? " (perhaps by the kernel, for lack of memory)" : "");
		else snprintf(r, sizeof r, "ended with code %d", WEXITSTATUS(st));
		if (sh->state != 1) { /* it has never worked: tell whoever started it and give up */
			note("%s", r);
			snprintf(sh->err, sizeof sh->err, "%.*s", (int)sizeof sh->err - 1, r);
			sh->state = 2;
			_exit(1);
		}
		sh->how = *r ? 1 : 2;
		if (!*r) { delay = 1; continue; } /* asked for on the page */
		if (mono() - t0 > 600) delay = 1;
		sh->rest++;
		snprintf(sh->last, sizeof sh->last, "%s%.*s", hung ? "it did not respond; " : "", (int)sizeof sh->last - 24, r);
		note("%s; starting again in %d s", sh->last, delay);
		if (told(delay * 1000)) { note("stopped"); log_flush(); _exit(0); }
		delay = delay > 150 ? 300 : delay * 2;
	}
}
static void service(void) { /* returns only in the process that does the work */
	void *m = mmap(0, sizeof *sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (m == MAP_FAILED) { perror("gwinfo"); exit(1); }
	sh = m;
	pid_t p = fork();
	if (p < 0) { perror("gwinfo"); exit(1); }
	if (p) { /* the terminal gets an answer: does it really work? */
		for (int i = 0; i < 400 && !sh->state && waitpid(p, 0, WNOHANG) != p; i++) usleep(50000);
		if (sh->state == 1) { printf("gwinfo " VERSION " is running as a service, process %d.\n", (int)p); exit(0); }
		fprintf(stderr, "gwinfo: %s\n", *sh->err ? sh->err : "it does not start, see " LOGFILE);
		exit(1);
	}
	setsid();
	umask(077);
	svc = 1;
	int z = open("/dev/null", O_RDWR);
	for (int i = 0; i < 3; i++) dup2(z, i);
	if (z > 2) close(z);
	if (!*ROOT && chdir("/")) {} /* does not matter */
	if (!claim()) { snprintf(sh->err, sizeof sh->err, "it is already running. See gwinfo --status"); sh->state = 2; _exit(1); }
	supervise();
}
