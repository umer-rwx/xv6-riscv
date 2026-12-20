#define FDT_PIPE    1
#define FDT_FILE    2
#define FDT_CONSOLE 3
#define FDT_DEV     4

struct fdinfo {
  int fd;
  int type;
};
