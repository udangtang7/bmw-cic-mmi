#ifndef CIC_RADIO_UNISTD_H
#define CIC_RADIO_UNISTD_H
#include <stddef.h>
#include <stdint.h>
typedef int32_t pid_t;
typedef int32_t ssize_t;
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define X_OK 1
#define _SC_OPEN_MAX 5
ssize_t read(int,void *,size_t);
ssize_t write(int,const void *,size_t);
int close(int);
int pipe(int [2]);
int fsync(int);
int unlink(const char *);
int link(const char *,const char *);
int32_t geteuid(void);
int access(const char *,int);
int isatty(int);
long sysconf(int);
pid_t fork(void);
int execv(const char *,char *const []);
void _exit(int) __attribute__((noreturn));
#endif
