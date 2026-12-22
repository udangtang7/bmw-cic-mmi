#ifndef CIC_RADIO_TIME_H
#define CIC_RADIO_TIME_H
/* QNX SH4 32-bit timespec used by the already-in-car AA backend. */
typedef long time_t;
struct timespec {time_t tv_sec;long tv_nsec;};
int nanosleep(const struct timespec *,struct timespec *);
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 2
int clock_gettime(int,struct timespec *);
#endif
