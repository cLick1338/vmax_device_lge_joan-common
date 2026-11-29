//Vmax
// Kernel microbenchmarks for joan: static, no libc, raw aarch64 syscalls.
// Usage: kbench list | kbench <test> [iterations]   -> prints "<test> <ns_per_op> <ops>"

typedef unsigned long u64;
typedef long s64;

#define NR_openat 56
#define NR_close 57
#define NR_pipe2 59
#define NR_read 63
#define NR_write 64
#define NR_newfstatat 79
#define NR_fstat 80
#define NR_exit 93
#define NR_exit_group 94
#define NR_futex 98
#define NR_clock_gettime 113
#define NR_sched_yield 124
#define NR_getppid 173
#define NR_socketpair 199
#define NR_munmap 215
#define NR_clone 220
#define NR_mmap 222
#define NR_wait4 260

static inline long sc(long n, long a, long b, long c, long d, long e, long f)
{
	register long x8 __asm__("x8") = n;
	register long x0 __asm__("x0") = a;
	register long x1 __asm__("x1") = b;
	register long x2 __asm__("x2") = c;
	register long x3 __asm__("x3") = d;
	register long x4 __asm__("x4") = e;
	register long x5 __asm__("x5") = f;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
	return x0;
}
#define S0(n) sc(n, 0, 0, 0, 0, 0, 0)
#define S1(n, a) sc(n, (long)(a), 0, 0, 0, 0, 0)
#define S2(n, a, b) sc(n, (long)(a), (long)(b), 0, 0, 0, 0)
#define S3(n, a, b, c) sc(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)
#define S4(n, a, b, c, d) sc(n, (long)(a), (long)(b), (long)(c), (long)(d), 0, 0)
#define S6(n, a, b, c, d, e, f) sc(n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))

void *memset(void *d, int c, u64 n)
{
	volatile unsigned char *p = d;
	while (n--)
		*p++ = (unsigned char)c;
	return d;
}

void *memcpy(void *d, const void *s, u64 n)
{
	volatile unsigned char *p = d;
	const unsigned char *q = s;
	while (n--)
		*p++ = *q++;
	return d;
}

static u64 slen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static void out(const char *s) { S3(NR_write, 1, s, slen(s)); }

static void outu(u64 v)
{
	char b[24]; int i = 23; b[i] = 0;
	do { b[--i] = '0' + v % 10; v /= 10; } while (v);
	out(b + i);
}

static long atol_(const char *s) { long v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); return v; }

static void die(const char *m) { out("kbench: "); out(m); out("\n"); S1(NR_exit_group, 2); }

struct ts { s64 s, ns; };
static u64 now(void) { struct ts t; S2(NR_clock_gettime, 1, &t); return (u64)t.s * 1000000000ull + t.ns; }

static long fork_(void) { return sc(NR_clone, 17 /* SIGCHLD */, 0, 0, 0, 0, 0); }
static void reap(long n) { int st; while (n-- > 0) S4(NR_wait4, -1, &st, 0, 0); }

static void *map(u64 len, int shared)
{
	long p = S6(NR_mmap, 0, len, 3 /* RW */, shared ? 0x21 : 0x22 /* SHARED|ANON : PRIVATE|ANON */, -1, 0);
	if (p < 0 && p > -4096) die("mmap");
	return (void *)p;
}

static void rd(int fd, void *b, u64 n) { char *p = b; while (n) { long r = S3(NR_read, fd, p, n); if (r <= 0) die("read"); p += r; n -= r; } }
static void wr(int fd, const void *b, u64 n) { const char *p = b; while (n) { long r = S3(NR_write, fd, p, n); if (r <= 0) die("write"); p += r; n -= r; } }

// Each test runs n ops and returns ops actually counted (ns/op = elapsed/ops)
static u64 t_syscall(u64 n) { for (u64 i = 0; i < n; i++) S0(NR_getppid); return n; }
static u64 t_yield(u64 n) { for (u64 i = 0; i < n; i++) S0(NR_sched_yield); return n; }

static u64 t_pipe(u64 n)
{
	int a[2], b[2]; char c = 0;
	if (S2(NR_pipe2, a, 0) || S2(NR_pipe2, b, 0)) die("pipe");
	if (!fork_()) { for (u64 i = 0; i < n; i++) { rd(a[0], &c, 1); wr(b[1], &c, 1); } S1(NR_exit, 0); }
	for (u64 i = 0; i < n; i++) { wr(a[1], &c, 1); rd(b[0], &c, 1); }
	reap(1);
	return n;
}

static void fwait(int *w, int v) { while (__atomic_load_n(w, __ATOMIC_ACQUIRE) != v) S4(NR_futex, w, 0 /* WAIT */, __atomic_load_n(w, __ATOMIC_RELAXED), 0); }
static void fset(int *w, int v) { __atomic_store_n(w, v, __ATOMIC_RELEASE); S3(NR_futex, w, 1 /* WAKE */, 1); }

static u64 t_futex(u64 n)
{
	int *w = map(4096, 1);
	*w = 0;
	if (!fork_()) { for (u64 i = 0; i < n; i++) { fwait(w, 1); fset(w, 2); } S1(NR_exit, 0); }
	for (u64 i = 0; i < n; i++) { fset(w, 1); fwait(w, 2); }
	reap(1);
	return n;
}

// hackbench-style: per group 20 senders x 20 receivers over unix stream sockets, 100-byte messages
#define HB_FDS 20
#define HB_MSG 100
static u64 t_hackbench(u64 loops)
{
	const int groups = 2; int ready[2], go[2]; char buf[HB_MSG];
	if (S2(NR_pipe2, ready, 0) || S2(NR_pipe2, go, 0)) die("pipe");
	memset(buf, 'k', sizeof(buf));
	for (int g = 0; g < groups; g++) {
		int sk[HB_FDS][2];
		for (int r = 0; r < HB_FDS; r++)
			if (S4(NR_socketpair, 1 /* AF_UNIX */, 1 /* STREAM */, 0, sk[r])) die("socketpair");
		for (int r = 0; r < HB_FDS; r++) {
			if (fork_()) continue;
			char c; S1(NR_close, go[1]); S3(NR_write, ready[1], "r", 1); S3(NR_read, go[0], &c, 1);
			for (u64 left = (u64)HB_FDS * loops * HB_MSG; left;) {
				long n = S3(NR_read, sk[r][0], buf, left < sizeof(buf) ? left : sizeof(buf));
				if (n <= 0) die("hackbench read");
				left -= n;
			}
			S1(NR_exit, 0);
		}
		for (int s = 0; s < HB_FDS; s++) {
			if (fork_()) continue;
			char c; S1(NR_close, go[1]); S3(NR_write, ready[1], "s", 1); S3(NR_read, go[0], &c, 1);
			for (u64 l = 0; l < loops; l++)
				for (int r = 0; r < HB_FDS; r++) wr(sk[r][1], buf, HB_MSG);
			S1(NR_exit, 0);
		}
		for (int r = 0; r < HB_FDS; r++) { S1(NR_close, sk[r][0]); S1(NR_close, sk[r][1]); }
	}
	char c; for (int i = 0; i < groups * HB_FDS * 2; i++) rd(ready[0], &c, 1);
	S1(NR_close, go[1]);	// EOF releases all children at once
	return 0;		// caller times from here; see run()
}

static u64 t_pagefault(u64 n)
{
	const u64 len = 32ull << 20; u64 pages = 0;
	while (pages < n) {
		volatile char *p = map(len, 0);
		for (u64 o = 0; o < len; o += 4096) p[o] = 1;
		S2(NR_munmap, p, len);
		pages += len / 4096;
	}
	return pages;
}

static u64 t_mmap(u64 n) { for (u64 i = 0; i < n; i++) S2(NR_munmap, map(64 << 10, 0), 64 << 10); return n; }

static const char *vfs_file = "/system/build.prop";
static u64 t_open(u64 n)
{
	char b[64]; char st[128];
	for (u64 i = 0; i < n; i++) {
		long fd = S4(NR_openat, -100, vfs_file, 0, 0);
		if (fd < 0) die("open");
		S2(NR_fstat, fd, st); S3(NR_read, fd, b, sizeof(b)); S1(NR_close, fd);
	}
	return n;
}

static u64 t_stat(u64 n)
{
	char st[128]; const char *p = "/system/etc/permissions/platform.xml";
	if (S4(NR_newfstatat, -100, p, st, 0)) p = vfs_file;
	for (u64 i = 0; i < n; i++)
		if (S4(NR_newfstatat, -100, p, st, 0)) die("stat");
	return n;
}

static u64 t_fork(u64 n) { for (u64 i = 0; i < n; i++) { if (!fork_()) S1(NR_exit, 0); reap(1); } return n; }

// Control: bulk pipe copy is dominated by hand-written copy_user asm, so compiler flags should not move it
static u64 t_pipebw(u64 mb)
{
	int a[2]; const u64 chunk = 64 << 10; char *b = map(chunk, 0);
	if (S2(NR_pipe2, a, 0)) die("pipe");
	if (!fork_()) { for (u64 i = 0; i < mb * 16; i++) rd(a[0], b, chunk); S1(NR_exit, 0); }
	for (u64 i = 0; i < mb * 16; i++) wr(a[1], b, chunk);
	reap(1);
	return mb << 10;	// per KB
}

struct test { const char *name; u64 (*fn)(u64); u64 def; const char *unit; };
static const struct test tests[] = {
	{ "syscall", t_syscall, 2000000, "getppid" },
	{ "yield", t_yield, 1000000, "sched_yield" },
	{ "pipe", t_pipe, 50000, "round trip" },
	{ "futex", t_futex, 50000, "round trip" },
	{ "hackbench", t_hackbench, 100, "run (2 groups, loops=n)" },
	{ "pagefault", t_pagefault, 131072, "4K fault" },
	{ "mmap", t_mmap, 200000, "64K mmap+munmap" },
	{ "open", t_open, 100000, "open+fstat+read+close" },
	{ "stat", t_stat, 200000, "fstatat" },
	{ "fork", t_fork, 2000, "fork+exit+wait" },
	{ "pipebw", t_pipebw, 1024, "KB (control)" },
};
#define NTESTS (sizeof(tests) / sizeof(tests[0]))

static void run(const struct test *t, u64 n)
{
	u64 t0 = now(), ops = t->fn(n);
	if (t->fn == t_hackbench) { t0 = now(); reap(2 * 2 * HB_FDS); ops = 1; }
	u64 dt = now() - t0;
	out(t->name); out(" "); outu(dt / ops); out("."); outu((dt % ops) * 100 / ops / 10); outu((dt % ops) * 100 / ops % 10);
	out(" "); outu(ops); out("\n");
}

long cmain(long *sp)
{
	long argc = sp[0]; char **argv = (char **)(sp + 1);
	if (argc < 2) die("usage: kbench list | all | <test> [iterations]");
	if (seq(argv[1], "list")) {
		for (u64 i = 0; i < NTESTS; i++) { out(tests[i].name); out(" default="); outu(tests[i].def); out(" ns per "); out(tests[i].unit); out("\n"); }
		return 0;
	}
	for (u64 i = 0; i < NTESTS; i++) {
		if (seq(argv[1], "all") || seq(argv[1], tests[i].name)) {
			run(&tests[i], argc > 2 ? (u64)atol_(argv[2]) : tests[i].def);
			if (!seq(argv[1], "all")) return 0;
		}
	}
	if (!seq(argv[1], "all")) die("unknown test");
	return 0;
}

__asm__(".globl _start\n_start:\n\tmov x29, #0\n\tmov x30, #0\n\tmov x0, sp\n\tbl cmain\n\tmov x8, #94\n\tsvc #0\n");
