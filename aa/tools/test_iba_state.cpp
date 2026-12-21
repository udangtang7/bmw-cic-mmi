// Host regression: the QNX plugin loader need not run an IbaState constructor.
#include "../src/plugin/iba_state.h"
#include <assert.h>

static IbaState initial;

static void assert_zero(const IbaState& s) {
    assert(!s.ready && !s.stopping && !s.failed && !s.deck_ready);
    for (int i=0; i<9; ++i)
        assert(!s.sent[i] && !s.result[i] && !s.handles[i] && !s.issued_at[i]);
}

int main() {
    assert_zero(initial);
    IbaState local = IbaState();
    assert_zero(local);
    local.checked();
    assert(local.issue(IBA_AUDIO, 1, 10));
    assert(!local.restart()); // pending native request
    assert(local.ack(IBA_AUDIO, 1, 0));
    assert(local.restart()); // failed request, no resources held
    assert(local.ready && local.untouched());
    local.ready = 0;
    assert_zero(local);
}
