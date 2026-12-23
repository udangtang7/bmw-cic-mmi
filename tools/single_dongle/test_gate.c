/* All paths refer to a private temporary directory on the host. */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include "cic_switch.h"

static void child_done(pid_t pid)
{
    int status;
    assert(pid > 0 && waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

static void ownership(void)
{
    struct cic_switch_ticket cp = CIC_SWITCH_TICKET_INIT;
    struct cic_switch_ticket aa = CIC_SWITCH_TICKET_INIT;
    struct cic_switch_ticket copy;
    pid_t child;
    assert(CIC_SWITCH_BUSY == EBUSY);
    assert(cic_switch_acquire(NULL, CIC_SWITCH_AA) == EINVAL);
    assert(cic_switch_acquire(&cp, 0) == EINVAL);
    assert(cic_switch_release(&cp) == EPERM);
    assert(!cic_switch_acquire(&cp, CIC_SWITCH_CP));
    assert(cic_switch_held(&cp) && cp.mode == CIC_SWITCH_CP);
    assert(fcntl(cp.fd, F_GETFD) & FD_CLOEXEC);
    assert(cic_switch_acquire(&cp, CIC_SWITCH_CP) == EBUSY);
    assert(cic_switch_acquire(&aa, CIC_SWITCH_AA) == EBUSY);
    copy = cp;
    assert(!cic_switch_held(&copy) && cic_switch_release(&copy) == EPERM);
    child = fork();
    if (!child) {
        assert(!cic_switch_held(&cp));
        assert(cic_switch_release(&cp) == EPERM);
        assert(cic_switch_acquire(&aa, CIC_SWITCH_AA) == EBUSY);
        _exit(0);
    }
    child_done(child);
    assert(!cic_switch_release(&cp));
    assert(!cic_switch_acquire(&aa, CIC_SWITCH_AA));
    assert(cic_switch_release(&cp) == EPERM);
    assert(cic_switch_acquire(&cp, CIC_SWITCH_CP) == EBUSY);
    assert(!cic_switch_release(&aa));
    assert(!cic_switch_acquire(&cp, CIC_SWITCH_CP));
    assert(!cic_switch_release(&cp));
    puts("PASS CP -> AA -> CP, duplicate, copy, inherited and stale releases");
}

static void fail_closed(void)
{
    struct cic_switch_ticket aa = CIC_SWITCH_TICKET_INIT;
    struct cic_switch_ticket cp = CIC_SWITCH_TICKET_INIT;
    pid_t child = fork();
    if (!child) {
        assert(!cic_switch_acquire(&aa, CIC_SWITCH_AA));
        _exit(0); /* no cleanup */
    }
    child_done(child);
    assert(cic_switch_acquire(&cp, CIC_SWITCH_CP) == EBUSY);
    assert(unlink(CIC_SWITCH_PATH) == 0); /* reset the test fixture only */

    assert(!cic_switch_acquire(&cp, CIC_SWITCH_CP));
    assert(unlink(CIC_SWITCH_PATH) == 0); /* simulate external replacement */
    assert(!cic_switch_acquire(&aa, CIC_SWITCH_AA));
    assert(cic_switch_release(&cp) == EIO);
    assert(cic_switch_held(&cp));
    assert(!cic_switch_release(&aa));
    assert(close(cp.fd) == 0);
    assert(!symlink("absent", CIC_SWITCH_PATH));
    assert(cic_switch_acquire(&aa, CIC_SWITCH_AA) == EBUSY);
    assert(unlink(CIC_SWITCH_PATH) == 0);
    puts("PASS orphaned marker, changed inode and symlink");
}

struct contender { struct cic_switch_ticket ticket; int mode, rc; };
static pthread_mutex_t start = PTHREAD_MUTEX_INITIALIZER;
static void *claim(void *arg)
{
    struct contender *c = arg;
    assert(!pthread_mutex_lock(&start));
    assert(!pthread_mutex_unlock(&start));
    c->rc = cic_switch_acquire(&c->ticket, c->mode);
    return NULL;
}

static void compete(void)
{
    struct contender c[2] = {
        {CIC_SWITCH_TICKET_INIT, CIC_SWITCH_CP, -1},
        {CIC_SWITCH_TICKET_INIT, CIC_SWITCH_AA, -1}
    };
    int i;
    for (i = 0; i < 200; ++i) {
        pthread_t a, b;
        int won;
        assert(!pthread_mutex_lock(&start));
        assert(!pthread_create(&a, NULL, claim, &c[i % 2]));
        assert(!pthread_create(&b, NULL, claim, &c[1 - i % 2]));
        assert(!pthread_mutex_unlock(&start));
        assert(!pthread_join(a, NULL));
        assert(!pthread_join(b, NULL));
        won = c[0].rc == 0 ? 0 : 1;
        assert(!c[won].rc && c[1 - won].rc == EBUSY);
        assert(!cic_switch_release(&c[won].ticket));
    }
    puts("PASS 200 pairs of competing same-process starts, exactly one winner");
}

int main(void)
{
    ownership();
    fail_closed();
    compete();
    return 0;
}
