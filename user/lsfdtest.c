#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/fcntl.h"
#include "kernel/fdinfo.h"
#include "user/user.h"

static int tests, fails, n0;

#define CHECK(c, msg) do { tests++; \
  if(c) printf("  [PASS] %s\n", msg); \
  else { fails++; printf("  [FAIL] %s (line %d)\n", msg, __LINE__); } \
} while(0)

#define CHECK_EQ(a, e, msg) do { int _a = (a), _e = (e); tests++; \
  if(_a == _e) printf("  [PASS] %s (= %d)\n", msg, _a); \
  else { fails++; \
    printf("  [FAIL] %s: got %d, want %d (line %d)\n", msg, _a, _e, __LINE__); } \
} while(0)

static char *
tname(int t)
{
  switch(t){
  case FDT_PIPE:    return "pipe";
  case FDT_FILE:    return "file";
  case FDT_CONSOLE: return "console";
  case FDT_DEV:     return "device";
  }
  return "???";
}

static void
section(char *s)
{
  printf("\n=== %s ===\n", s);
}

// type of fd in snapshot, 0 if absent
static int
ty(struct fdinfo *fi, int n, int fd)
{
  for(int i = 0; i < n; i++)
    if(fi[i].fd == fd)
      return fi[i].type;
  return 0;
}

// snapshot + print table
static int
show(char *label, int pid, struct fdinfo *fi)
{
  int n = lsfd(pid, fi, NOFILE);
  printf("  lsfd(pid=%d) [%s] -> %d\n", pid, label, n);
  for(int i = 0; i < n; i++)
    printf("      fd %d: %s\n", fi[i].fd, tname(fi[i].type));
  return n;
}

static void
t_baseline(void)
{
  struct fdinfo a[NOFILE], b[NOFILE];
  int pid = getpid();
  section("baseline: fresh process");
  int n = n0 = show("baseline", pid, a);
  CHECK_EQ(n, 3, "exactly 3 fds open");
  for(int fd = 0; fd < 3; fd++)
    CHECK_EQ(ty(a, n, fd), FDT_CONSOLE, "std fd is console");
  CHECK(a[0].fd == 0 && a[1].fd == 1 && a[2].fd == 2, "entries in ascending fd order");

  printf("  calling lsfd again, expecting identical result\n");
  int m = lsfd(pid, b, NOFILE);
  CHECK_EQ(m, n, "repeat call same count");
  int same = 1;
  for(int i = 0; i < n && i < m; i++)
    if(a[i].fd != b[i].fd || a[i].type != b[i].type)
      same = 0;
  CHECK(same, "repeat call same contents");
}

static void
t_types(void)
{
  struct fdinfo fi[NOFILE];
  int p[2];
  section("types: pipe, file, console, other device");

  CHECK(pipe(p) == 0, "pipe() succeeded");
  printf("  pipe -> read fd %d, write fd %d\n", p[0], p[1]);
  int ff = open("README", O_RDONLY);
  printf("  open README -> fd %d\n", ff);
  int cf = open("console", O_RDWR);
  printf("  open console -> fd %d\n", cf);
  mknod("tdev", 2, 0);
  int df = open("tdev", O_RDWR);
  printf("  mknod tdev major 2, open -> fd %d\n", df);
  CHECK(ff >= 0 && cf >= 0 && df >= 0, "all opens succeeded");

  int n = show("after opens", getpid(), fi);
  CHECK_EQ(n, n0 + 5, "count = baseline + pipe(2) + file + console + dev");
  CHECK_EQ(ty(fi, n, p[0]), FDT_PIPE, "pipe read end is pipe");
  CHECK_EQ(ty(fi, n, p[1]), FDT_PIPE, "pipe write end is pipe");
  CHECK_EQ(ty(fi, n, ff), FDT_FILE, "README is file");
  CHECK_EQ(ty(fi, n, cf), FDT_CONSOLE, "console opened by name is console");
  CHECK_EQ(ty(fi, n, df), FDT_DEV, "major-2 node is generic device");

  close(p[0]); close(p[1]); close(ff); close(cf); close(df);
  unlink("tdev");
  printf("  closed everything, removed tdev\n");
  n = show("after closes", getpid(), fi);
  CHECK_EQ(n, n0, "back to baseline");
}

static void
t_dup(void)
{
  struct fdinfo fi[NOFILE];
  section("dup: two descriptors, one open file");
  int ff = open("README", O_RDONLY);
  int d = dup(ff);
  printf("  open README -> fd %d, dup -> fd %d\n", ff, d);
  int n = show("after dup", getpid(), fi);
  CHECK_EQ(n, n0 + 2, "dup adds exactly one entry");
  CHECK_EQ(ty(fi, n, ff), FDT_FILE, "original is file");
  CHECK_EQ(ty(fi, n, d), FDT_FILE, "duplicate is file");

  close(ff);
  printf("  closed original fd %d\n", ff);
  n = show("after closing original", getpid(), fi);
  CHECK_EQ(ty(fi, n, ff), 0, "original absent");
  CHECK_EQ(ty(fi, n, d), FDT_FILE, "duplicate still listed");
  close(d);
}

static void
t_closed(void)
{
  struct fdinfo fi[NOFILE];
  section("closed descriptors and slot reuse");
  int a = open("README", O_RDONLY);
  printf("  open README -> fd %d\n", a);
  int n = show("open", getpid(), fi);
  CHECK_EQ(ty(fi, n, a), FDT_FILE, "open fd listed");

  close(a);
  printf("  close(%d)\n", a);
  n = show("closed", getpid(), fi);
  CHECK_EQ(ty(fi, n, a), 0, "closed fd not listed");
  CHECK_EQ(n, n0, "count back to baseline");

  int b = open("README", O_RDONLY);
  printf("  reopen -> fd %d\n", b);
  CHECK_EQ(b, a, "kernel reuses lowest free fd");
  n = show("reopened", getpid(), fi);
  CHECK_EQ(ty(fi, n, b), FDT_FILE, "reused slot listed again");
  close(b);
}

static void
t_max(void)
{
  struct fdinfo fi[NOFILE], big[64];
  int pid = getpid();
  section("max argument: truncation and bounds");
  int a = open("README", O_RDONLY);
  int b = open("README", O_RDONLY);
  int total = n0 + 2;
  printf("  table has %d entries (fds up to %d)\n", total, b);

  CHECK_EQ(lsfd(pid, fi, 0), 0, "max=0 returns 0");
  CHECK_EQ(lsfd(pid, fi, 1), 1, "max=1 returns 1");
  CHECK_EQ(fi[0].fd, 0, "max=1 keeps lowest fd");
  CHECK_EQ(lsfd(pid, fi, 2), 2, "max=2 returns 2");
  CHECK_EQ(fi[1].fd, 1, "second entry is fd 1");
  CHECK_EQ(lsfd(pid, fi, -1), -1, "negative max rejected");

  printf("  filling 64-entry buffer with 0xff sentinels, then calling\n");
  memset(big, 0xff, sizeof(big));
  int n = lsfd(pid, big, 64);
  CHECK_EQ(n, total, "large max returns every entry");
  CHECK(big[n].fd == -1 && big[n].type == -1, "entry past n untouched");
  CHECK_EQ(big[n-1].fd, b, "last entry is highest fd");
  close(a); close(b);
}

static void
t_full(void)
{
  struct fdinfo fi[NOFILE];
  int fds[NOFILE], k = 0;
  section("full descriptor table");
  while(k < NOFILE){
    int f = open("README", O_RDONLY);
    if(f < 0) break;
    fds[k++] = f;
  }
  printf("  opened %d extra fds until open() failed\n", k);
  CHECK_EQ(k, NOFILE - n0, "table fills exactly to NOFILE");
  CHECK(open("README", O_RDONLY) < 0, "open on full table fails");
  int n = show("full", getpid(), fi);
  CHECK_EQ(n, NOFILE, "snapshot has NOFILE entries");
  int missing = 0;
  for(int i = 0; i < NOFILE; i++)
    if(ty(fi, n, i) == 0)
      missing++;
  CHECK_EQ(missing, 0, "every slot 0..NOFILE-1 populated");
  for(int i = 0; i < k; i++)
    close(fds[i]);
  printf("  closed the extra fds\n");
  CHECK_EQ(lsfd(getpid(), fi, NOFILE), n0, "drained back to baseline");
}

static void
t_badpid(void)
{
  struct fdinfo fi[NOFILE];
  section("invalid PID policy: return -1");
  printf("  policy: pid must name a live (non-unused, non-zombie) process\n");
  CHECK_EQ(lsfd(0, fi, NOFILE), -1, "pid 0 (unused slots carry pid 0)");
  CHECK_EQ(lsfd(-1, fi, NOFILE), -1, "pid -1");
  CHECK_EQ(lsfd(9999, fi, NOFILE), -1, "pid 9999 never created");
  CHECK_EQ(lsfd(0x7fffffff, fi, NOFILE), -1, "pid INT_MAX");
}

static void
t_badbuf(void)
{
  int pid = getpid();
  section("bad user buffers");
  CHECK_EQ(lsfd(pid, (struct fdinfo*)0x3fffffffffUL, 4), -1, "address at top of VA space");
  CHECK_EQ(lsfd(pid, (struct fdinfo*)0x80000000UL, 4), -1, "kernel address");
  CHECK_EQ(lsfd(pid, (struct fdinfo*)0x3fffffffffUL, 0), 0, "bad buffer but max=0: never touched");

  uint64 top = ((uint64)sbrk(0) + 4095) & ~4095UL;
  printf("  heap ends at page boundary %p; buffer starts 4 bytes before\n", (void*)top);
  CHECK_EQ(lsfd(pid, (struct fdinfo*)(top - 4), 4), -1, "buffer straddling unmapped page");
}

static void
t_init(void)
{
  struct fdinfo fi[NOFILE];
  section("inspecting another process: init (pid 1)");
  int n = show("init", 1, fi);
  CHECK(n >= 3, "init has at least 3 fds");
  for(int fd = 0; fd < 3; fd++)
    CHECK_EQ(ty(fi, n, fd), FDT_CONSOLE, "init std fd is console");
}

static void
t_child(void)
{
  struct fdinfo fi[NOFILE];
  char c;
  int sp[2], hold[2];
  section("child process: inherited then modified table");
  pipe(sp); pipe(hold);
  int ff = open("README", O_RDONLY);
  printf("  parent: README fd %d, sync pipe %d/%d, hold pipe %d/%d\n",
         ff, sp[0], sp[1], hold[0], hold[1]);

  int pid = fork();
  if(pid == 0){
    close(sp[0]); close(hold[1]); close(0);
    write(sp[1], "x", 1);
    read(hold[0], &c, 1);
    exit(0);
  }
  printf("  forked child pid %d; waiting for it to close fds 0, %d, %d\n",
         pid, sp[0], hold[1]);
  read(sp[0], &c, 1);

  int n = show("child", pid, fi);
  CHECK_EQ(n, n0 + 2, "child entry count");
  CHECK_EQ(ty(fi, n, 0), 0, "child closed fd 0");
  CHECK_EQ(ty(fi, n, 1), FDT_CONSOLE, "child fd 1 console");
  CHECK_EQ(ty(fi, n, 2), FDT_CONSOLE, "child fd 2 console");
  CHECK_EQ(ty(fi, n, ff), FDT_FILE, "child inherited README");
  CHECK_EQ(ty(fi, n, sp[1]), FDT_PIPE, "child kept sync write end");
  CHECK_EQ(ty(fi, n, hold[0]), FDT_PIPE, "child kept hold read end");
  CHECK_EQ(ty(fi, n, sp[0]), 0, "child closed sync read end");
  CHECK_EQ(ty(fi, n, hold[1]), 0, "child closed hold write end");

  int pn = show("parent, unaffected", getpid(), fi);
  CHECK_EQ(ty(fi, pn, 0), FDT_CONSOLE, "parent fd 0 still open");

  write(hold[1], "x", 1);
  wait(0);
  printf("  child released and reaped\n");
  CHECK_EQ(lsfd(pid, fi, NOFILE), -1, "reaped child rejected");
  close(sp[0]); close(sp[1]); close(hold[0]); close(hold[1]); close(ff);
}

static void
t_zombie(void)
{
  struct fdinfo fi[NOFILE];
  section("zombie and reaped processes");
  int pid = fork();
  if(pid == 0)
    exit(0);
  printf("  forked child %d, exits immediately, parent does not wait yet\n", pid);
  pause(10);
  CHECK_EQ(lsfd(pid, fi, NOFILE), -1, "zombie rejected");
  wait(0);
  printf("  reaped child %d\n", pid);
  CHECK_EQ(lsfd(pid, fi, NOFILE), -1, "reaped pid rejected");
}

static void
t_stress(void)
{
  struct fdinfo fi[NOFILE];
  int n3 = 0, n4 = 0, bad = 0, N = 2000;
  section("stress: poll a child that opens/closes in a tight loop");
  int pid = fork();
  if(pid == 0){
    for(;;){
      int f = open("README", O_RDONLY);
      if(f >= 0) close(f);
    }
  }
  printf("  child %d churning; taking %d samples\n", pid, N);
  for(int i = 0; i < N; i++){
    int n = lsfd(pid, fi, NOFILE);
    if(n == 3) n3++;
    else if(n == 4) n4++;
    else { bad++; continue; }
    for(int j = 0; j < n; j++)
      if(fi[j].type < FDT_PIPE || fi[j].type > FDT_DEV)
        bad++;
  }
  printf("  samples: %d saw 3 fds, %d saw 4 fds, %d bad\n", n3, n4, bad);
  CHECK_EQ(bad, 0, "counts and types stay sane under races");
  kill(pid);
  wait(0);
}

int
main(void)
{
  printf("lsfdtest starting (pid %d)\n", getpid());
  t_baseline();
  t_types();
  t_dup();
  t_closed();
  t_max();
  t_full();
  t_badpid();
  t_badbuf();
  t_init();
  t_child();
  t_zombie();
  t_stress();

  printf("\n=== summary ===\n");
  printf("  %d checks, %d passed, %d failed\n", tests, tests - fails, fails);
  printf(fails ? "  RESULT: FAIL\n" : "  RESULT: ALL PASS\n");
  exit(fails ? 1 : 0);
}
