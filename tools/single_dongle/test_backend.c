/* Actual AA cleanup code with synthetic process state, no radio or projection. */
#include <assert.h>
#include "cicaa.c"
#include "aa_pair_ui.c"

int main(void)
{
    assert(cicaa_switch_idle() == 1);
    g_busy = 1;
    assert(cicaa_switch_idle() == 0);
    worker_done();
    assert(cicaa_switch_idle() == 1);
    g_launch_uncertain = 1;
    worker_done();
    assert(!cicaa_busy() && cicaa_switch_idle() == -1);

    g_launch_uncertain = 0; /* new fixture */
    child = getpid(); /* waiting for ourselves must fail with ECHILD */
    assert(cicaa_switch_idle() == 0);
    assert(cicaa_pair_poll(NULL) == PAIR_FAILED);
    assert(cicaa_switch_idle() == -1);
    puts("PASS AA worker idle, uncertain supervisor, unreaped pairing helper");
    return 0;
}
