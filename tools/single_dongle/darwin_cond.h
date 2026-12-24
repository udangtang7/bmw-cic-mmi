/* Host tests only, for the fork's two Bluetooth units that use monotonic
   absolute timed waits. Darwin supplies a relative pthread wait instead. */
#include <time.h>
#include <errno.h>
#include <pthread.h>
static inline int bt_attr_clock(pthread_condattr_t *a,clockid_t id) {
    (void)a;
    return id == CLOCK_MONOTONIC ? 0 : EINVAL;
}
static inline int bt_cond_wait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *until) {
    struct timespec now,remaining;
    if (clock_gettime(CLOCK_MONOTONIC,&now) != 0) return errno;
    remaining.tv_sec=until->tv_sec-now.tv_sec;
    remaining.tv_nsec=until->tv_nsec-now.tv_nsec;
    if (remaining.tv_nsec<0) { remaining.tv_nsec+=1000000000L; --remaining.tv_sec; }
    if (remaining.tv_sec<0) return ETIMEDOUT;
    return pthread_cond_timedwait_relative_np(c,m,&remaining);
}
#define pthread_condattr_setclock bt_attr_clock
#define pthread_cond_timedwait bt_cond_wait
