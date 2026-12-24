/* Synthetic RFCOMM traffic only. No radio, pairing data or vehicle is used. */
#include "bt_rfcomm.h"
#include "cp_log.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#ifndef CIC_AA_HEADSET_TRIGGER
#error This test needs CIC_AA_HEADSET_TRIGGER
#endif

enum { SABM = 0x3f, UA = 0x73, DM = 0x1f, DISC = 0x53, UIH = 0xef, CREDIT = 0xff };

struct session {
    int initiator;
    unsigned sent, ready, closed;
    struct cp_stream *stream;
    struct bt_rfcomm *rf;
    uint8_t last[700];
    size_t len;
};

static int tx(void *arg, const uint8_t *p, size_t n)
{
    struct session *s = arg;
    assert(n >= 4 && n <= sizeof(s->last));
    assert(bt_rfcomm_fcs(p, (p[1] & ~16) == UIH ? 2 : 3) == p[n - 1]);
    ++s->sent;
    s->len = n;
    memcpy(s->last, p, n);
    return 0;
}

static void ready(void *arg, struct cp_stream *stream)
{
    struct session *s = arg;
    assert(stream && stream == bt_rfcomm_stream(s->rf));
    ++s->ready;
    s->stream = stream;
}

static void closed(void *arg)
{
    struct session *s = arg;
    ++s->closed;
}

/* Inject a single frame from the simulated phone. */
static void frame(struct session *s, unsigned dlci, unsigned ctrl,
                  const uint8_t *p, size_t n, int credits, int corrupt)
{
    uint8_t b[128];
    size_t idx = 3;
    int cr = ctrl == UA || ctrl == DM ? s->initiator : !s->initiator;
    assert(n < 120);
    b[0] = (uint8_t)((dlci << 2) | (cr << 1) | 1);
    if (corrupt == 3)
        b[0] ^= 2; /* wrong C/R with a valid FCS */
    if (corrupt == 4)
        b[0] &= (uint8_t)~1u; /* unsupported extended address */
    b[1] = (uint8_t)ctrl;
    b[2] = (uint8_t)((n << 1) | 1);
    if (credits >= 0)
        b[idx++] = (uint8_t)credits;
    if (n)
        memcpy(b + idx, p, n);
    idx += n;
    b[idx++] = bt_rfcomm_fcs(b, (ctrl & ~16u) == UIH ? 2 : 3) ^ (corrupt == 1);
    if (corrupt == 2)
        b[idx++] = 0;
    bt_rfcomm_input(s->rf, b, idx);
}

static void ctrl(struct session *s, unsigned dlci, unsigned type)
{
    frame(s, dlci, type, NULL, 0, -1, 0);
}

static void msc(struct session *s, uint8_t dlci, int cmd)
{
    uint8_t p[] = { cmd ? 0xe3 : 0xe1, 5, (uint8_t)((dlci << 2) | 3), 0x8d };
    frame(s, 0, UIH, p, sizeof p, -1, 0);
}

static void pn(struct session *s, uint8_t dlci, int cmd, uint8_t mtu, int flow)
{
    uint8_t p[] = { cmd ? 0x83 : 0x81, 17, dlci, flow ? (cmd ? 0xf0 : 0xe0) : 0,
                    0, 0, mtu, 0, 0, flow ? 7 : 0 };
    frame(s, 0, UIH, p, sizeof p, -1, 0);
}

static void expect(const struct session *s, int dlci, int type)
{
    assert(s->sent && (s->last[0] >> 2) == dlci && s->last[1] == type);
}

static void test(int initiator, int hsp_credit, int close_mux)
{
    struct session s;
    memset(&s, 0, sizeof s);
    s.initiator = initiator;
    struct bt_rfcomm_ops ops = {tx, ready, closed, &s};
    const uint8_t hsp = initiator ? 12 : 18; /* remote AG 6 or our headset 9 */
    const uint8_t aa = initiator ? 17 : 16;
    const uint8_t wrong = aa ^ 1;
    const uint8_t msg[] = {1, 7, 3};
    uint8_t buf[64] = {0};
    unsigned before;

    assert(!bt_rfcomm_create_aa_trigger(initiator, 0, 9, &ops));
    assert(!bt_rfcomm_create_aa_trigger(initiator, 8, 8, &ops));
    assert(!bt_rfcomm_create_aa_trigger(initiator, 8, 31, &ops));
    assert(!bt_rfcomm_create_aa_trigger(initiator, 8, 9, NULL));
    s.rf = bt_rfcomm_create_aa_trigger(initiator, 8, 9, &ops);
    assert(s.rf && !bt_rfcomm_stream(s.rf));
    ctrl(&s, aa, SABM);
    expect(&s, aa, DM);
    if (initiator) {
        assert(bt_rfcomm_connect(s.rf, 0) == -1);
        assert(bt_rfcomm_connect(s.rf, 6) == 0);
        expect(&s, 0, SABM);
        assert(bt_rfcomm_connect(s.rf, 5) == -1);
        ctrl(&s, 0, UA);
        expect(&s, 0, UIH);
        assert(s.last[3] == 0x83 && s.last[5] == hsp);
        before = s.sent;
        pn(&s, aa, 0, 64, 1);
        pn(&s, hsp, 1, 64, 1);
        ctrl(&s, hsp, UA);
        assert(s.sent == before);
        pn(&s, hsp, 0, 23, hsp_credit);
        expect(&s, hsp, SABM);
        ctrl(&s, hsp, UA);
    } else {
        assert(bt_rfcomm_connect(s.rf, 6) == -1);
        ctrl(&s, 0, SABM);
        expect(&s, 0, UA);
        pn(&s, hsp, 1, 23, hsp_credit);
        assert(s.last[3] == 0x81 && s.last[5] == hsp);
        ctrl(&s, hsp, SABM);
    }
    expect(&s, 0, UIH);
    assert(s.last[3] == 0xe3 && (s.last[5] >> 2) == hsp);
    msc(&s, hsp, 1);
    assert(s.last[3] == 0xe1 && (s.last[5] >> 2) == hsp);
    assert(!s.ready && !bt_rfcomm_stream(s.rf));
    ctrl(&s, wrong, SABM);
    expect(&s, wrong, DM);
    before = s.sent;
    pn(&s, wrong, 1, 48, 1);
    pn(&s, aa | 0x40, 1, 48, 1);
    pn(&s, aa, 1, 22, 1);
    msc(&s, wrong, 1);
    msc(&s, aa, 1);
    ctrl(&s, aa, UA); /* No locally opened AA data DLC. */
    frame(&s, aa, SABM, NULL, 0, -1, 1);
    frame(&s, aa, SABM, NULL, 0, -1, 2);
    frame(&s, aa, SABM, NULL, 0, -1, 3);
    frame(&s, aa, SABM, NULL, 0, -1, 4);
    assert(s.sent == before && !s.ready);

    pn(&s, aa, 1, 64, !hsp_credit);
    assert(s.last[3] == 0x81 && s.last[5] == aa && s.last[9] == 64);
    ctrl(&s, aa, SABM);
    assert(s.last[3] == 0xe3 && (s.last[5] >> 2) == aa);
    msc(&s, hsp, 1);
    msc(&s, aa, 0);
    assert(!s.ready);
    const uint8_t malformed[] = {0xe3, 5, (uint8_t)((aa << 2) | 3), 0x8d, 0};
    frame(&s, 0, UIH, malformed, sizeof malformed, -1, 0);
    frame(&s, 0, UIH, malformed, sizeof malformed - 1, -1, 1);
    assert(!s.ready);
    msc(&s, aa, 1);
    msc(&s, aa, 1);
    assert(s.ready == 1 && s.stream && !s.closed);

    before = s.sent;
    frame(&s, hsp, hsp_credit ? CREDIT : UIH, msg, sizeof msg, hsp_credit ? 5 : -1, 0);
    if (hsp_credit) {
        expect(&s, hsp, CREDIT);
        assert(s.len == 5 && s.last[3] == 1);
    } else {
        assert(s.sent == before);
    }
    frame(&s, wrong, UIH, msg, sizeof msg, -1, 0);
    frame(&s, aa, UIH, msg, sizeof msg, -1, 1);
    frame(&s, aa, UIH, msg, sizeof msg, -1, 2);
    assert(s.stream->read(s.stream, buf, sizeof buf, 0) == 0);
    frame(&s, aa, hsp_credit ? UIH : CREDIT, msg, sizeof msg, hsp_credit ? -1 : 1, 0);
    assert(s.stream->read(s.stream, buf, sizeof buf, 0) == (int)sizeof msg);
    assert(!memcmp(msg, buf, sizeof msg));
    if (!hsp_credit)
        expect(&s, aa, CREDIT);
    before = s.sent;
    assert(s.stream->write(s.stream, buf, sizeof buf) == 0 && s.sent == before + 1);
    expect(&s, aa, UIH);
    assert(s.len == sizeof buf + 4); /* HSP MTU 23 did not shrink AA. */
    ctrl(&s, hsp, DISC);
    expect(&s, hsp, UA);
    ctrl(&s, hsp, DM);
    assert(!s.closed && s.ready == 1);
    frame(&s, aa, UIH, msg, sizeof msg, -1, 0);
    assert(s.stream->read(s.stream, buf, sizeof buf, 0) == (int)sizeof msg);
    ctrl(&s, close_mux ? 0 : aa, DISC);
    assert(s.closed == 1 && !bt_rfcomm_stream(s.rf));
    assert(s.stream->read(s.stream, buf, sizeof buf, 0) == -1);
    assert(s.stream->write(s.stream, msg, sizeof msg) == -1);
    ctrl(&s, 0, DISC);
    ctrl(&s, aa, SABM);
    msc(&s, aa, 1);
    assert(s.closed == 1 && s.ready == 1);
    bt_rfcomm_destroy(s.rf);
}

static void *wait_for_aa(void *arg)
{
    struct cp_stream *stream = arg;
    uint8_t b;
    assert(stream->read(stream, &b, 1, -1) == -1);
    return NULL;
}

static void *wait_for_credit(void *arg)
{
    struct cp_stream *stream = arg;
    const uint8_t b = 1;
    assert(stream->write(stream, &b, 1) == -1);
    return NULL;
}

static void link_loss(void)
{
    struct session s = {0};
    struct bt_rfcomm_ops ops = {tx, ready, closed, &s};
    pthread_t reader, writer;
    const uint8_t b = 1;
    const uint8_t hsp_data[] = {1, 2};
    s.rf = bt_rfcomm_create_aa_trigger(0, 8, 9, &ops);
    assert(s.rf);
    ctrl(&s, 0, SABM);
    pn(&s, 18, 1, 64, 1);
    ctrl(&s, 18, SABM);
    msc(&s, 18, 1);
    pn(&s, 16, 1, 64, 1);
    ctrl(&s, 16, SABM);
    msc(&s, 16, 1);
    assert(s.ready == 1 && s.stream);
    for (int i = 0; i < 7; ++i)
        assert(s.stream->write(s.stream, &b, 1) == 0);
    /* These credits and data must not unblock either AA operation. */
    frame(&s, 18, CREDIT, hsp_data, sizeof hsp_data, 7, 0);
    assert(!pthread_create(&reader, NULL, wait_for_aa, s.stream));
    assert(!pthread_create(&writer, NULL, wait_for_credit, s.stream));
    bt_rfcomm_link_down(s.rf);
    assert(!pthread_join(reader, NULL));
    assert(!pthread_join(writer, NULL));
    assert(!bt_rfcomm_stream(s.rf));
    bt_rfcomm_destroy(s.rf);
}

int main(void)
{
    cp_log_threshold = CP_LOG_OFF;
    link_loss();
    test(0, 1, 1);
    test(0, 0, 0);
    test(1, 1, 0);
    test(1, 0, 1);
    puts("PASS AA RFCOMM mux: initiator/responder, strict DLCIs, HSP isolation, independent credits and teardown");
    return 0;
}
