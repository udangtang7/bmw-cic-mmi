// No vehicle, USB, DSP, firmware or external receiver. Exercise the actual
// C++98 HMI decisions with fake receiver callbacks and a private host gate.
#include <assert.h>
#include <time.h>
#ifdef __APPLE__
#define clock_gettime(id, tp) clock_gettime((id) ? CLOCK_MONOTONIC : CLOCK_REALTIME, (tp))
#endif
#include "cpl/src/plugin/cpl_hmi.cpp"


// Any unexpected call to a platform receiver export must fail the test.
#include <stdlib.h>
extern "C" {
int cicplay_start(void) { abort(); }
int cicplay_busy(void) { abort(); }
int cicplay_video_ready(void) { abort(); }
const char* cicplay_status(void) { abort(); }
const char* cicplay_result(void) { abort(); }
int cicplay_input(int, int, int) { abort(); }
int cicplay_location(const struct cpl_location*) { abort(); }
int cicplay_video_route(int) { abort(); }
int cicplay_watch_start(void) { abort(); }
void cicplay_watch_stop(void) { abort(); }
int cicplay_arrivals(void) { abort(); }
int cicplay_apple_present(void) { abort(); }
int cicplay_usb_hung(void) { abort(); }
int cicplay_voice_wanted(void) { abort(); }
void cicplay_voice_connection(int) { abort(); }
int cicplay_prompt_wanted(void) { abort(); }
void cicplay_prompt_connection(int) { abort(); }
int cicplay_dra300_probe(void) { abort(); }
int cicplay_audio_state(void) { abort(); }
int cicplay_rgb_offered(void) { abort(); }
int cicplay_rgb_start(void) { abort(); }
int cicplay_rgb_poll(void) { abort(); }
void cicplay_rgb_stop(void) { abort(); }
int cicplay_l1_state(void) { abort(); }
int cicplay_l1_take(void) { abort(); }
void cicplay_l1_release(const char*) { abort(); }
void cicplay_l1_assert(const char*) { abort(); }
unsigned long cicplay_l1_hmi_shows(void) { abort(); }
int cicplay_take_request_ui(void) { abort(); }
int cicplay_call_state(void) { abort(); }
}

static int busy, stops, starts;
static int fake_busy() { return busy; }
static int fake_start() {
    assert(cic_switch_held(&g_cp_ticket));
    ++starts;
    return -1;  // fail before any platform hook could run
}
static int fake_stop(int event, int, int) {
    assert(event == CICPLAY_IN_BYEBYE);
    ++stops;
    return 0;
}
int main() {
    void* app = &starts;
    g_hmi_tid = pthread_self();
    g_iba_marshal_ok = 1;
    auto_runtime_init();
    g_cp_start = fake_start;
    g_cp_busy = fake_busy;
    g_cp_input = fake_stop;
    struct cic_switch_ticket aa = CIC_SWITCH_TICKET_INIT;

    assert(!do_connect(app, 1) && !starts);
    assert(!cic_switch_acquire(&aa, CIC_SWITCH_AA));
    assert(!do_connect(app, 0) && !starts);
    assert(!cic_switch_release(&aa));
    assert(!do_connect(app, 0) && starts == 1);
    assert(!cic_switch_held(&g_cp_ticket));

    assert(!cic_switch_acquire(&g_cp_ticket, CIC_SWITCH_CP));
    g_cp_polling = busy = 1;
    hmi_on_disconnect(app);
    assert(stops == 1 && cic_switch_held(&g_cp_ticket));
    assert(cic_switch_acquire(&aa, CIC_SWITCH_AA) == CIC_SWITCH_BUSY);
    // Even a premature end event may not release a live transport.
    g_hmi_jobs = JOB_CP_ENDED | JOB_CONNECT_AUTO;
    g_auto_command = 1;
    auto_tick(app);
    assert(starts == 1 && cic_switch_held(&g_cp_ticket));
    busy = 0;
    g_rgb_pending = 1;
    auto_tick(app);
    assert(cic_switch_held(&g_cp_ticket));
    g_rgb_pending = 0;
    g_p.st = P_REL;
    auto_tick(app);
    assert(cic_switch_held(&g_cp_ticket));
    g_p.st = P_IDLE;
    auto_tick(app);
    assert(!cic_switch_held(&g_cp_ticket));
    assert(!cic_switch_acquire(&aa, CIC_SWITCH_AA));
    assert(!cic_switch_release(&aa));

    // Phone left before the first picture. One final tick suffices.
    assert(!cic_switch_acquire(&g_cp_ticket, CIC_SWITCH_CP));
    g_cp_polling = 1;
    g_hmi_jobs = JOB_CP_ENDED;
    auto_tick(app);
    assert(!cic_switch_held(&g_cp_ticket));

    // A normal display stop must wait for the last audio ACK.
    assert(!cic_switch_acquire(&g_cp_ticket, CIC_SWITCH_CP));
    g_cp_polling = 1;
    g_iba_tid = g_hmi_tid;
    g_iba.checked();
    assert(g_iba.issue(CPL_OP_AUDIO, 7, mono_ms()));
    assert(g_iba.ack(CPL_OP_AUDIO, 7, 1));
    assert(g_iba.issue(CPL_OP_SHOW, 0, mono_ms()));
    assert(g_iba.ack(CPL_OP_SHOW, 0, 1));
    g_iba.stopping = 1;
    assert(g_iba.issue(CPL_OP_HIDE, 0, mono_ms()));
    assert(g_iba.ack(CPL_OP_HIDE, 0, 1));
    assert(g_iba.issue(CPL_OP_RELEASE, 9, mono_ms()));
    g_auto_player.phase = AUTO_PLAYING;
    g_hmi_jobs = JOB_CP_ENDED;
    auto_tick(app);
    assert(g_auto_player.phase == AUTO_STOPPING && cic_switch_held(&g_cp_ticket));
    iba_release_ack(0, 9);
    auto_tick(app);
    assert(g_auto_player.phase == AUTO_IDLE && !cic_switch_held(&g_cp_ticket));
    assert(!cic_switch_acquire(&aa, CIC_SWITCH_AA));
    assert(!cic_switch_release(&aa));

    // A timed-out helper is ambiguous. Repeated ticks must not unlock it.
    assert(!cic_switch_acquire(&g_cp_ticket, CIC_SWITCH_CP));
    g_cp_polling = g_cp_helper_error = 1;
    g_hmi_jobs = JOB_CP_ENDED;
    auto_tick(app);
    auto_tick(app);
    assert(cic_switch_acquire(&aa, CIC_SWITCH_AA) == CIC_SWITCH_BUSY);
    assert(!cic_switch_release(&g_cp_ticket)); // test fixture cleanup
    return 0;
}
