#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/fcntl.h"
#include "kernel/fdinfo.h"
#include "user/user.h"

static int checks, fails, n0, verbose = 1;
static char *cur = "";

static void
result(int ok, char *msg, int line, int got, int want, int eq)
{
  checks++;
  if(ok){
    if(verbose)
      printf("ok %d - %s: %s\n", checks, cur, msg);
    return;
  }
  fails++;
  if(eq)
    printf("not ok %d - %s: %s (got %d, want %d) [line %d]\n",
           checks, cur, msg, got, want, line);
  else
    printf("not ok %d - %s: %s [line %d]\n", checks, cur, msg, line);
}

#define CHECK(c, msg) result((c) != 0, msg, __LINE__, 0, 0, 0)
#define CHECK_EQ(a, e, msg) do { int _a = (a), _e = (e); \
  result(_a == _e, msg, __LINE__, _a, _e, 1); } while(0)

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

// type of fd in snapshot, 0 if absent
static int
ty(struct fdinfo *fi, int n, int fd)
{
  for(int i = 0; i < n; i++)
    if(fi[i].fd == fd)
      return fi[i].type;
  return 0;
}

static int
get(int pid, struct fdinfo *fi)
{
  return lsfd(pid, fi, NOFILE);
}

static void
t_baseline(void)
{
  struct fdinfo a[NOFILE], b[NOFILE];
  int n = n0 = get(getpid(), a);
  CHECK_EQ(n, 3, "fd count");
  CHECK_EQ(ty(a, n, 0), FDT_CONSOLE, "fd 0 is console");
  CHECK_EQ(ty(a, n, 1), FDT_CONSOLE, "fd 1 is console");
  CHECK_EQ(ty(a, n, 2), FDT_CONSOLE, "fd 2 is console");
  CHECK(a[0].fd == 0 && a[1].fd == 1 && a[2].fd == 2, "ascending order");
  int m = get(getpid(), b);
  CHECK_EQ(m, n, "repeat call count");
  int same = 1;
  for(int i = 0; i < n && i < m; i++)
    if(a[i].fd != b[i].fd || a[i].type != b[i].type)
      same = 0;
  CHECK(same, "repeat call contents");
}

static void
t_types(void)
{
  struct fdinfo fi[NOFILE];
  int p[2];
  CHECK(pipe(p) == 0, "pipe created");
  int ff = open("README", O_RDONLY);
  int cf = open("console", O_RDWR);
  mknod("tdev", 2, 0);
  int df = open("tdev", O_RDWR);
  CHECK(ff >= 0 && cf >= 0 && df >= 0, "opens succeed");

  int n = get(getpid(), fi);
  CHECK_EQ(n, n0 + 5, "count with pipe+file+console+dev");
  CHECK_EQ(ty(fi, n, p[0]), FDT_PIPE, "pipe read end");
  CHECK_EQ(ty(fi, n, p[1]), FDT_PIPE, "pipe write end");
  CHECK_EQ(ty(fi, n, ff), FDT_FILE, "regular file");
  CHECK_EQ(ty(fi, n, cf), FDT_CONSOLE, "console opened by name");
  CHECK_EQ(ty(fi, n, df), FDT_DEV, "non-console device");

  close(p[0]); close(p[1]); close(ff); close(cf); close(df);
  unlink("tdev");
  CHECK_EQ(get(getpid(), fi), n0, "back to baseline");
}

static void
t_dup(void)
{
  struct fdinfo fi[NOFILE];
  int ff = open("README", O_RDONLY);
  int d = dup(ff);
  int n = get(getpid(), fi);
  CHECK_EQ(n, n0 + 2, "dup adds an entry");
  CHECK_EQ(ty(fi, n, ff), FDT_FILE, "original is file");
  CHECK_EQ(ty(fi, n, d), FDT_FILE, "duplicate is file");
  close(ff);
  n = get(getpid(), fi);
  CHECK_EQ(ty(fi, n, ff), 0, "original absent after close");
  CHECK_EQ(ty(fi, n, d), FDT_FILE, "duplicate survives");
  close(d);
}

static void
t_closed(void)
{
  struct fdinfo fi[NOFILE];
  int a = open("README", O_RDONLY);
  int n = get(getpid(), fi);
  CHECK_EQ(ty(fi, n, a), FDT_FILE, "open fd listed");
  close(a);
  n = get(getpid(), fi);
  CHECK_EQ(ty(fi, n, a), 0, "closed fd absent");
  CHECK_EQ(n, n0, "count after close");
  int b = open("README", O_RDONLY);
  CHECK_EQ(b, a, "lowest fd reused");
  n = get(getpid(), fi);
  CHECK_EQ(ty(fi, n, b), FDT_FILE, "reused slot listed");
  close(b);
}

static void
t_max(void)
{
  struct fdinfo fi[NOFILE], big[64];
  int pid = getpid();
  int a = open("README", O_RDONLY);
  int b = open("README", O_RDONLY);

  CHECK_EQ(lsfd(pid, fi, 0), 0, "max=0 returns 0");
  CHECK_EQ(lsfd(pid, fi, 1), 1, "max=1 returns 1");
  CHECK_EQ(fi[0].fd, 0, "max=1 keeps lowest fd");
  CHECK_EQ(lsfd(pid, fi, 2), 2, "max=2 returns 2");
  CHECK_EQ(fi[1].fd, 1, "second entry is fd 1");
  CHECK_EQ(lsfd(pid, fi, -1), -1, "negative max rejected");

  memset(big, 0xff, sizeof(big));
  int n = lsfd(pid, big, 64);
  CHECK_EQ(n, n0 + 2, "large max returns all");
  CHECK(big[n].fd == -1 && big[n].type == -1, "nothing written past n");
  CHECK_EQ(big[n-1].fd, b, "last entry is highest fd");
  close(a); close(b);
}

static void
t_full(void)
{
  struct fdinfo fi[NOFILE];
  int fds[NOFILE], k = 0;
  while(k < NOFILE){
    int f = open("README", O_RDONLY);
    if(f < 0) break;
    fds[k++] = f;
  }
  CHECK_EQ(k, NOFILE - n0, "table fills to NOFILE");
  CHECK(open("README", O_RDONLY) < 0, "open on full table fails");
  int n = get(getpid(), fi);
  CHECK_EQ(n, NOFILE, "full table count");
  int missing = 0;
  for(int i = 0; i < NOFILE; i++)
    if(ty(fi, n, i) == 0)
      missing++;
  CHECK_EQ(missing, 0, "every slot populated");
  for(int i = 0; i < k; i++)
    close(fds[i]);
  CHECK_EQ(get(getpid(), fi), n0, "drained to baseline");
}

static void
t_badpid(void)
{
  struct fdinfo fi[NOFILE];
  CHECK_EQ(get(0, fi), -1, "pid 0");
  CHECK_EQ(get(-1, fi), -1, "pid -1");
  CHECK_EQ(get(9999, fi), -1, "pid 9999");
  CHECK_EQ(get(0x7fffffff, fi), -1, "pid INT_MAX");
}

static void
t_badbuf(void)
{
  int pid = getpid();
  CHECK_EQ(lsfd(pid, (struct fdinfo*)0x3fffffffffUL, 4), -1, "top of VA space");
  CHECK_EQ(lsfd(pid, (struct fdinfo*)0x80000000UL, 4), -1, "kernel address");
  CHECK_EQ(lsfd(pid, (struct fdinfo*)0x3fffffffffUL, 0), 0, "bad buffer with max=0");
  uint64 top = ((uint64)sbrk(0) + 4095) & ~4095UL;
  CHECK_EQ(lsfd(pid, (struct fdinfo*)(top - 4), 4), -1, "straddles unmapped page");
}

static void
t_init(void)
{
  struct fdinfo fi[NOFILE];
  int n = get(1, fi);
  CHECK(n >= 3, "init has fds");
  CHECK_EQ(ty(fi, n, 0), FDT_CONSOLE, "init fd 0");
  CHECK_EQ(ty(fi, n, 1), FDT_CONSOLE, "init fd 1");
  CHECK_EQ(ty(fi, n, 2), FDT_CONSOLE, "init fd 2");
}

static void
t_child(void)
{
  struct fdinfo fi[NOFILE];
  char c;
  int sp[2], hold[2];
  pipe(sp); pipe(hold);
  int ff = open("README", O_RDONLY);

  int pid = fork();
  if(pid == 0){
    close(sp[0]); close(hold[1]); close(0);
    write(sp[1], "x", 1);
    read(hold[0], &c, 1);
    exit(0);
  }
  read(sp[0], &c, 1);

  int n = get(pid, fi);
  CHECK_EQ(n, n0 + 2, "child count");
  CHECK_EQ(ty(fi, n, 0), 0, "child closed fd 0");
  CHECK_EQ(ty(fi, n, 1), FDT_CONSOLE, "child fd 1");
  CHECK_EQ(ty(fi, n, 2), FDT_CONSOLE, "child fd 2");
  CHECK_EQ(ty(fi, n, ff), FDT_FILE, "child inherited file");
  CHECK_EQ(ty(fi, n, sp[1]), FDT_PIPE, "child sync write end");
  CHECK_EQ(ty(fi, n, hold[0]), FDT_PIPE, "child hold read end");
  CHECK_EQ(ty(fi, n, sp[0]), 0, "child closed sync read end");
  CHECK_EQ(ty(fi, n, hold[1]), 0, "child closed hold write end");

  int pn = get(getpid(), fi);
  CHECK_EQ(ty(fi, pn, 0), FDT_CONSOLE, "parent fd 0 unaffected");

  write(hold[1], "x", 1);
  wait(0);
  CHECK_EQ(get(pid, fi), -1, "reaped child rejected");
  close(sp[0]); close(sp[1]); close(hold[0]); close(hold[1]); close(ff);
}

static void
t_zombie(void)
{
  struct fdinfo fi[NOFILE];
  int pid = fork();
  if(pid == 0)
    exit(0);
  pause(10);
  CHECK_EQ(get(pid, fi), -1, "zombie rejected");
  wait(0);
  CHECK_EQ(get(pid, fi), -1, "reaped pid rejected");
}

// Child table is {0,1,2 console} plus, transiently, fd 3 = README.
// Sample until both shapes have been seen (at least 2000 samples).
static void
t_stress(void)
{
  struct fdinfo fi[NOFILE];
  int n3 = 0, n4 = 0, bad = 0;
  int pid = fork();
  if(pid == 0){
    for(;;){
      int f = open("README", O_RDONLY);
      if(f >= 0) close(f);
    }
  }
  for(int i = 0; i < 50000; i++){
    int n = get(pid, fi);
    int ok = (n == 3 || n == 4);
    if(ok){
      for(int j = 0; j < n; j++)
        if(fi[j].fd != j)
          ok = 0;
      for(int fd = 0; fd < 3; fd++)
        if(ty(fi, n, fd) != FDT_CONSOLE)
          ok = 0;
      if(n == 4 && ty(fi, n, 3) != FDT_FILE)
        ok = 0;
    }
    if(!ok){
      if(++bad <= 3){
        printf("# bad snapshot n=%d:", n);
        for(int j = 0; j < n; j++)
          printf(" %d:%s", fi[j].fd, tname(fi[j].type));
        printf("\n");
      }
    } else if(n == 3)
      n3++;
    else
      n4++;
    if(i >= 1999 && n3 > 0 && n4 > 0)
      break;
  }
  CHECK_EQ(bad, 0, "every snapshot has exact slots and types");
  if(!(n3 > 0 && n4 > 0))
    printf("# n3=%d n4=%d\n", n3, n4);
  CHECK(n3 > 0 && n4 > 0, "both table shapes observed");
  kill(pid);
  wait(0);
}

// Check the whole stream, including that there are no extra bytes.
static void
checkclioutput(char *label, char *path, char *stream, char *want)
{
  char buf[128];
  int fd = open(path, O_RDONLY);
  int n = -1;
  int len = strlen(want);
  if(fd >= 0){
    n = read(fd, buf, sizeof(buf));
    close(fd);
  }
  int ok = n == len && memcmp(buf, want, len) == 0;
  if(!ok)
    printf("# %s: %s differs from expected output\n", label, stream);
  result(ok, stream, __LINE__, 0, 0, 0);
}

static void
runcli(char *label, char **argv, int want, char *out, char *err)
{
  int st = -99;
  int pid = fork();
  if(pid == 0){
    close(1);
    if(open("lsfd.out", O_CREATE | O_TRUNC | O_WRONLY) != 1)
      exit(99);
    close(2);
    if(open("lsfd.err", O_CREATE | O_TRUNC | O_WRONLY) != 2)
      exit(99);
    if(argv[1] == 0){
      int ends[2];
      if(pipe(ends) < 0)
        exit(99);
    }
    exec(argv[0], argv);
    exit(99);
  }
  if(pid > 0)
    wait(&st);
  result(st == want, label, __LINE__, st, want, 1);
  checkclioutput(label, "lsfd.out", "stdout", out);
  checkclioutput(label, "lsfd.err", "stderr", err);
}

static void
t_cli(void)
{
  char *self[]  = {"lsfd", 0};
  char *one[]   = {"lsfd", "1", 0};
  char *nopid[] = {"lsfd", "9999", 0};
  char *junk[]  = {"lsfd", "1junk", 0};
  char *zero[]  = {"lsfd", "0", 0};
  char *neg[]   = {"lsfd", "-1", 0};
  char *ovf[]   = {"lsfd", "2147483648", 0};
  char *empty[] = {"lsfd", "", 0};
  char *extra[] = {"lsfd", "1", "extra", 0};

  runcli("lsfd (self) exits 0", self, 0,
         "0\tconsole\n1\tfile\n2\tfile\n3\tpipe\n4\tpipe\n", "");
  runcli("lsfd 1 exits 0", one, 0, "0\tconsole\n1\tconsole\n2\tconsole\n", "");
  runcli("lsfd 9999 exits 1", nopid, 1, "", "lsfd: no such live process 9999\n");
  runcli("lsfd 1junk exits 1", junk, 1, "", "lsfd: invalid pid '1junk'\n");
  runcli("lsfd 0 exits 1", zero, 1, "", "lsfd: invalid pid '0'\n");
  runcli("lsfd -1 exits 1", neg, 1, "", "lsfd: invalid pid '-1'\n");
  runcli("lsfd 2147483648 exits 1", ovf, 1, "", "lsfd: invalid pid '2147483648'\n");
  runcli("lsfd '' exits 1", empty, 1, "", "lsfd: invalid pid ''\n");
  runcli("lsfd 1 extra exits 1", extra, 1, "", "usage: lsfd [pid]\n");
  unlink("lsfd.out");
  unlink("lsfd.err");
}

static void
runtest(char *name, void (*f)(void))
{
  cur = name;
  f();
}

int
main(int argc, char *argv[])
{
  if(argc > 1 && strcmp(argv[1], "-q") == 0)
    verbose = 0;

  runtest("baseline", t_baseline);
  runtest("types", t_types);
  runtest("dup", t_dup);
  runtest("closed", t_closed);
  runtest("max", t_max);
  runtest("full", t_full);
  runtest("badpid", t_badpid);
  runtest("badbuf", t_badbuf);
  runtest("init", t_init);
  runtest("child", t_child);
  runtest("zombie", t_zombie);
  runtest("stress", t_stress);
  runtest("cli", t_cli);

  printf("1..%d\n", checks);
  if(fails){
    printf("# %d of %d checks FAILED\n", fails, checks);
    exit(1);
  }
  printf("# all %d checks passed\n", checks);
  exit(0);
}
