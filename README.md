# CS-333 Module 21 - lsfd

BSCS-14 A, Group Gp-A17, Fall 2026

| Name | CMS ID |
| --- | --- |
| Muhammad Umer Tariq | 511651 |
| Muhammad Ahsan Qadeer | 505963 |

## What lsfd does

`lsfd` shows a process's open file descriptors and their types. Run it on its own to see its own descriptors, or give it a PID to inspect a live process. It skips closed slots and gives an error for an invalid PID.

## Build and run

The tested commit is `f12cc83`. The xv6 base before the module changes is `fa2ddcb`. The tests ran on Windows with MSYS2, RISC-V GCC 16.1.0, GNU Binutils 2.47.20260726, and QEMU 11.2.0. The guest had 3 CPUs and 128 MiB of RAM.

You need GNU Make, a host C compiler, Perl, `bc`, RISC-V GCC and binutils, and `qemu-system-riscv64` (7.2 or newer). From the root of the source tree, run:

```sh
make clean
make qemu CPUS=3
```

The Makefile usually picks up the RISC-V toolchain on its own. If it doesn't, pass the prefix for your tools, for example `make qemu CPUS=3 TOOLPREFIX=riscv64-unknown-elf-`.

### If you're building in MSYS2 UCRT64

The host-side `mkfs` tool needs binary file I/O on Windows. Run these commands in the UCRT64 shell from the source root. The extra header is temporary and only used to compile the Windows copy of `mkfs`.

```sh
make clean
mkfs_compat="$(mktemp -d)/mkfs-host-compat.h"
cat > "$mkfs_compat" <<'EOF'
#include <fcntl.h>
#include <io.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int host_open(const char *name, int flags, ...)
{
  return _open(name, flags | _O_BINARY, _S_IREAD | _S_IWRITE);
}

#define open host_open
#define bzero(dst, size) memset((dst), 0, (size))
#define bcopy(src, dst, size) memmove((dst), (src), (size))
#define index(str, ch) strchr((str), (ch))
EOF

gcc -I. -include "$mkfs_compat" -o mkfs/mkfs.exe mkfs/mkfs.c
make qemu CPUS=3 TOOLPREFIX=riscv64-unknown-elf-
```

## Tests

Once you see the xv6 shell prompt, run:

```text
lsfdtest
usertests
```

`lsfdtest` checks console, file, pipe, and closed descriptors. It also checks bad PIDs, buffer limits, concurrent snapshots, and the exact output from the command. It passed all 94 checks in each of three QEMU runs. The full `usertests` run printed `ALL TESTS PASSED`.

For a quick demo, try these in xv6:

```text
lsfd
lsfd | cat
lsfd > demo; cat demo; rm demo
lsfd 1junk
```

FD 1 should show up as console, pipe, and file in the first three cases. The last command should print `lsfd: invalid pid '1junk'`.

The original xv6 notes are in [README](README).
