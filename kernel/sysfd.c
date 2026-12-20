#include "types.h"
#include "riscv.h"
#include "param.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "fdinfo.h"

extern struct proc proc[NPROC];

// Returns number of entries written, or -1 on bad pid / bad args.
uint64
sys_lsfd(void)
{
  int pid, max, n = 0;
  uint64 uaddr;
  struct fdinfo tmp[NOFILE];
  struct proc *p, *me = myproc();

  argint(0, &pid);
  argaddr(1, &uaddr);
  argint(2, &max);
  if(max < 0)
    return -1;

  for(p = proc; p < &proc[NPROC]; p++){
    acquire(&p->lock);
    if(p->pid == pid && p->state != UNUSED && p->state != ZOMBIE)
      break;
    release(&p->lock);
  }
  if(p == &proc[NPROC])
    return -1;                       // policy: unknown/dead pid

  for(int i = 0; i < NOFILE && n < max; i++){
    struct file *f = p->ofile[i];
    if(f == 0)
      continue;                      // closed slot
    tmp[n].fd = i;
    if(f->type == FD_PIPE)
      tmp[n].type = FDT_PIPE;
    else if(f->type == FD_INODE)
      tmp[n].type = FDT_FILE;
    else if(f->type == FD_DEVICE)
      tmp[n].type = (f->major == CONSOLE) ? FDT_CONSOLE : FDT_DEV;
    else
      continue;
    n++;
  }
  release(&p->lock);

  if(n > 0 && copyout(me->pagetable, me->sz, uaddr, (char*)tmp,
                      n * sizeof(struct fdinfo)) < 0)
    return -1;
  return n;
}
