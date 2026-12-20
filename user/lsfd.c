#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/fdinfo.h"
#include "user/user.h"

static char *names[] = {"?", "pipe", "file", "console", "device"};

// strict positive decimal that fits in an int; -1 on any error
static int
parsepid(char *s)
{
  long v = 0;
  if(*s < '0' || *s > '9')
    return -1;
  for(; *s; s++){
    if(*s < '0' || *s > '9')
      return -1;
    v = v * 10 + (*s - '0');
    if(v > 2147483647)
      return -1;
  }
  return v > 0 ? (int)v : -1;
}

int
main(int argc, char *argv[])
{
  int pid;

  if(argc > 2){
    fprintf(2, "usage: lsfd [pid]\n");
    exit(1);
  }
  if(argc == 2){
    pid = parsepid(argv[1]);
    if(pid < 0){
      fprintf(2, "lsfd: invalid pid '%s'\n", argv[1]);
      exit(1);
    }
  } else
    pid = getpid();

  struct fdinfo fi[NOFILE];
  int n = lsfd(pid, fi, NOFILE);
  if(n < 0){
    fprintf(2, "lsfd: no such live process %d\n", pid);
    exit(1);
  }
  for(int i = 0; i < n; i++)
    printf("%d\t%s\n", fi[i].fd, names[fi[i].type]);
  exit(0);
}
