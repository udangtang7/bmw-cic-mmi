#ifndef CIC_RADIO_PTHREAD_H
#define CIC_RADIO_PTHREAD_H
#include <stdint.h>
#include <time.h>
/* Two-word sync objects and initializer observed in libcicaa.so .data.
 * Only default attributes are used by the SDK-free transport. */
typedef struct { uint32_t a,b; } pthread_mutex_t;
typedef struct { uint32_t a,b; } pthread_cond_t;
typedef struct pthread_mutexattr pthread_mutexattr_t;
typedef struct pthread_condattr pthread_condattr_t;
#define PTHREAD_MUTEX_INITIALIZER {0x80000000u,0xffffffffu}
int pthread_mutex_init(pthread_mutex_t *,const pthread_mutexattr_t *);
int pthread_mutex_destroy(pthread_mutex_t *);
int pthread_mutex_lock(pthread_mutex_t *);
int pthread_mutex_unlock(pthread_mutex_t *);
int pthread_cond_init(pthread_cond_t *,const pthread_condattr_t *);
int pthread_cond_destroy(pthread_cond_t *);
int pthread_cond_broadcast(pthread_cond_t *);
int pthread_cond_timedwait(pthread_cond_t *,pthread_mutex_t *,const struct timespec *);
#endif
