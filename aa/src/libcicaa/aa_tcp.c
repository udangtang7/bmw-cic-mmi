/* Experimental AA transport; distributed under aa/LICENSE.md. */
#include "aa_tcp.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <sys/socket.h>
#include <time.h>

#ifdef MSG_NOSIGNAL
#define AA_SEND_FLAGS MSG_NOSIGNAL
#else
#define AA_SEND_FLAGS 0
#endif

static int64_t monotonic_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* 1 ready, 0 deadline, -1 fatal. POLLHUP is readable (EOF or queued data). */
static int wait_fd(int fd, short events, int64_t deadline)
{
    struct pollfd p;
    int rc, remaining;
    int64_t now;
    p.fd = fd; p.events = events;
    for (;;) {
        now = monotonic_ms();
        if (now < 0) return -1;
        remaining = now >= deadline ? 0 : (int)(deadline - now);
        p.revents = 0;
        rc = poll(&p, 1, remaining);
        if (rc < 0 && errno == EINTR) {
            if (now >= deadline) return 0;
            continue;
        }
        if (rc <= 0) return rc;
        if (p.revents & POLLNVAL) { errno = EBADF; return -1; }
        if (p.revents & (events | POLLHUP | POLLERR)) return 1;
        if (now >= deadline) return 0;
    }
}

static int tcp_send(void *opaque, const unsigned char *buf, int n)
{
    struct aa_tcp *ctx = opaque;
    int sent = 0, rc;
    int64_t deadline = monotonic_ms();
    if (deadline < 0 || n < 0 || (!buf && n)) return -1;
    deadline += ctx->send_timeout_ms;
    while (sent < n) {
        int64_t now = monotonic_ms();
        if (now < 0) return -1;
        if (now >= deadline) { errno = ETIMEDOUT; return -1; }
        rc = wait_fd(ctx->fd, POLLOUT, deadline);
        if (rc <= 0) { if (!rc) errno = ETIMEDOUT; return -1; }
        rc = (int)send(ctx->fd, buf + sent, (size_t)(n - sent), AA_SEND_FLAGS);
        if (rc > 0) { sent += rc; continue; }
        if (rc < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (!rc) errno = EPIPE;
        return -1;
    }
    return sent;
}

static int tcp_recv(void *opaque, unsigned char *buf, int n, int timeout_ms)
{
    struct aa_tcp *ctx = opaque;
    int rc;
    int64_t deadline = monotonic_ms();
    if (deadline < 0 || !buf || n <= 0 || timeout_ms < 0) return -1;
    deadline += timeout_ms;
    for (;;) {
        rc = wait_fd(ctx->fd, POLLIN, deadline);
        if (rc <= 0) return rc;
        rc = (int)recv(ctx->fd, buf, (size_t)n, 0);
        if (rc > 0) return rc;
        if (!rc) { errno = ECONNRESET; return -1; }
        if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) return -1;
        { int64_t now = monotonic_ms(); if (now < 0) return -1; if (now >= deadline) return 0; }
    }
}

int aa_tcp_attach(struct aa_tcp *ctx, int fd, int send_timeout_ms,
                  aa_transport_t *transport)
{
    int flags, type;
    socklen_t len = sizeof type;
    struct sockaddr_storage peer;
    socklen_t peerlen = sizeof peer;
    if (!ctx || !transport || fd < 0 || send_timeout_ms <= 0) { errno = EINVAL; return -1; }
    if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) != 0) return -1;
    if (type != SOCK_STREAM) { errno = EINVAL; return -1; }
    if (getpeername(fd, (struct sockaddr *)&peer, &peerlen) != 0) return -1;
#ifndef MSG_NOSIGNAL
#ifdef SO_NOSIGPIPE
    { int one = 1; if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one) != 0) return -1; }
#else
    /* Never change the CIC HMI's process-global SIGPIPE policy. */
    errno = ENOTSUP;
    return -1;
#endif
#endif
    flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return -1;
    ctx->fd = fd; ctx->send_timeout_ms = send_timeout_ms;
    transport->ctx = ctx; transport->send = tcp_send; transport->recv = tcp_recv;
    return 0;
}
