/* Independent, cooperative HMI session gate. Both modules may run in the
 * same HmiMain process, so process-scoped fcntl locks cannot arbitrate here.
 * A crash intentionally leaves the volatile name in place: a child process
 * could still be using the radio. Never remove someone else's marker. */
#include "cic_switch.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef CIC_SWITCH_PATH
#if defined(__QNX__) || defined(__QNXNTO__)
#define CIC_SWITCH_PATH "/dev/shmem/cic.mmi.radio.inuse"
#else
#error Set CIC_SWITCH_PATH to a private scratch path for host tests
#endif
#endif

int cic_switch_held(const struct cic_switch_ticket *t)
{
    return t && t->owner == t && t->fd >= 0 && t->pid == getpid();
}

/* Verify that the directory entry still names the file we created.
 * The directory must be trusted. No other participant may remove it. */
static int check_name(int fd)
{
    struct stat held, named;
    if (fstat(fd, &held) || lstat(CIC_SWITCH_PATH, &named)) return errno;
    if (held.st_ino != named.st_ino || held.st_dev != named.st_dev) return EIO;
#if !defined(__QNX__) && !defined(__QNXNTO__)
    /* Neutrino 6.3.2 exposes /dev/shmem objects as S_IFNAM. On the host
     * the test directory must instead contain single-link regular files. */
    if (held.st_nlink != 1 || !S_ISREG(named.st_mode)) return EIO;
#endif
    return 0;
}

int cic_switch_acquire(struct cic_switch_ticket *t, int mode)
{
    int fd, rc;
    if (!t || (mode != CIC_SWITCH_AA && mode != CIC_SWITCH_CP)) return EINVAL;
    if (t->owner || t->fd != -1) return CIC_SWITCH_BUSY;
    fd = open(CIC_SWITCH_PATH, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (fd < 0) return errno == EEXIST ? CIC_SWITCH_BUSY : errno;
    rc = check_name(fd);
    if (rc) {
        close(fd); /* fail closed on an unexpected filesystem */
        return rc;
    }
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1) {
        rc = errno;
        if (!check_name(fd)) unlink(CIC_SWITCH_PATH);
        close(fd);
        return rc;
    }
    t->pid = getpid();
    t->fd = fd;
    t->mode = mode;
    t->owner = t;
    return 0;
}

int cic_switch_release(struct cic_switch_ticket *t)
{
    int rc;
    if (!cic_switch_held(t)) return EPERM;
    rc = check_name(t->fd);
    if (rc) return rc;
    if (unlink(CIC_SWITCH_PATH)) return errno;
    /* unlink is the handoff point. Never retry it, even if close fails. */
    close(t->fd);
    t->owner = 0;
    t->pid = t->mode = 0;
    t->fd = -1;
    return 0;
}
