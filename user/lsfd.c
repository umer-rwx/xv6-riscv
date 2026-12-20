#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/fdinfo.h"
#include "user/user.h"

static char *names[] = {"?", "pipe", "file", "console", "device"};

int
main(int argc, char *argv[])
{
  int pid = argc > 1 ? atoi(argv[1]) : getpid();
  struct fdinfo fi[NOFILE];
  int n = lsfd(pid, fi, NOFILE);
  if(n < 0){
    fprintf(2, "lsfd: bad pid %d\n", pid);
    exit(1);
  }
  for(int i = 0; i < n; i++)
    printf("%d\t%s\n", fi[i].fd, names[fi[i].type]);
  exit(0);
}
