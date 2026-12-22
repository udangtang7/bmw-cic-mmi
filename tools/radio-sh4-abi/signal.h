#ifndef CIC_RADIO_SIGNAL_H
#define CIC_RADIO_SIGNAL_H
#include <stdint.h>
typedef struct { uint32_t bits[2]; } sigset_t;
#define SIG_SETMASK 2
int sigfillset(sigset_t *);
int pthread_sigmask(int,const sigset_t *,sigset_t *);
#endif
