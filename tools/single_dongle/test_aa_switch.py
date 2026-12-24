from pathlib import Path
from tempfile import TemporaryDirectory
from subprocess import run
# The plugin's private 32-bit HMI ABI cannot be linked by the host. Compile
# its actual decision functions with substitutes for platform callbacks.
root = Path(__file__).resolve().parents[2]
s = (root/"aa/src/plugin/AAPlugin.cpp").read_text()
with TemporaryDirectory() as work:
    d=Path(work)
    cpp=d/"hmi.cpp"
    # Host fakes selected controls, without the target-only HMI ABI.
    gate=s[s.index('static bool switch_begin('):s.index('\n#endif\n\n/* ======================= AA session')]
    policy=s[s.index('#ifdef CIC_SINGLE_DONGLE\n// Local to this plugin'):s.index('\n#endif\n#ifndef CIC_SINGLE_DONGLE\nstatic int autoconnect_enabled')]
    autoconnect=s[s.index('static int autoconnect_ready() {'):s.index('static volatile int g_ptt_state')]
    cpp.write_text(r'''
#include <assert.h>
#include <string.h>
#include "cic_switch.h"
#include "aa_connection_policy.h"
#define AAP_DIR "/nonexistent"
namespace bmw { struct PluginApp {}; }
enum { AUTO_IDLE=0, MODEL_STATUS=42, CICAA_IN_BYEBYE=7 };
static int backend=1, auto_work, waiting, resources, cancels, byes, call_mode=-1;
static int g_hmi_tid=1, g_iba_marshal_ok=1, g_aux_mtx_ok=1, g_aux_tid_ok=1, g_iba_queue_ready=1;
static int g_aa_polling, g_pair_active, g_live_disp, g_speech_have, g_menu_hidden, g_iba_restore_failed, g_iba_suspended;
static int g_switch_shutdown, g_switch_watch, g_switch_mic, g_switch_dsp_uncertain, g_switch_poll_tid, g_switch_joinable, g_switch_fault, g_switch_closing;
static int enabled=1, ready=1, g_native_backend=1;
static cic_switch_ticket g_switch_ticket=CIC_SWITCH_TICKET_INIT;
static int fake_start(const char*const*args,int mode) {assert(!strcmp(args[6],"8"));call_mode=mode;return 0;}
static int (*g_aa_start_auto)(const char*const*,int)=fake_start;
static int file_exists(const char*p){return strstr(p,"backend21.on")?enabled:ready;}
static struct {int phase;} g_auto_player;
struct NativeBackend {NativeBackend(bmw::PluginApp*){} bool busy(){return resources;}};
static void ui(bmw::PluginApp*,unsigned,const char*){}
static int auto_busy_control(){return auto_work;}
static int auto_pending(){return waiting;}
static int auto_is_shutdown(){return 0;}
static int pthread_self(){return 1;}
static int pthread_join(int,void*){return 0;}
static int fake_idle(){return backend;}
static int fake_busy(){return backend==0;}
static int fake_cancel(){++cancels;return cancels==1;}
static int fake_bye(int kind,int,int){assert(kind==CICAA_IN_BYEBYE);++byes;return 0;}
static int (*g_switch_idle)()=fake_idle, (*g_aa_busy)()=fake_busy, (*g_aa_cancel_pending)()=fake_cancel;
static int (*g_aa_input)(int,int,int)=fake_bye;
''' + policy + autoconnect + gate + r'''
int main() {
    bmw::PluginApp a;
    cic_switch_ticket cp=CIC_SWITCH_TICKET_INIT;
    assert(!autoconnect_ready());
    assert(start_selected()!=0);
    assert(!cic_switch_acquire(&cp,CIC_SWITCH_CP));
    assert(!switch_begin(&a,MODEL_STATUS));
    assert(!cic_switch_release(&cp));
    assert(switch_begin(&a,MODEL_STATUS));
    assert(!switch_begin(&a,MODEL_STATUS));
    assert(!switch_toggle_transport(&a));
    ready=0; assert(start_selected()!=0 && call_mode==-1); ready=1;
    g_native_backend=0; assert(start_selected()!=0 && call_mode==-1); g_native_backend=1;
    assert(!start_selected() && call_mode==AA_MODE_WIRELESS);
    backend=0; switch_cancel(); assert(cancels==1 && byes==0);
    switch_cancel(); assert(cancels==2 && byes==1);
    switch_drain(&a); assert(cic_switch_held(&g_switch_ticket));
    backend=1;
    g_switch_joinable=1;
    int *flags[]={&g_pair_active,&g_aa_polling,&auto_work,&waiting,&g_speech_have,&g_switch_mic,&g_auto_player.phase,&resources,&g_live_disp,&g_menu_hidden};
    for(unsigned i=0;i<sizeof(flags)/sizeof(flags[0]);++i) {
        *flags[i]=1; switch_drain(&a);
        assert(cic_switch_acquire(&cp,CIC_SWITCH_CP)==CIC_SWITCH_BUSY);
        *flags[i]=0;
    }
    switch_drain(&a); assert(!g_switch_joinable && !cic_switch_held(&g_switch_ticket));
    assert(!cic_switch_acquire(&cp,CIC_SWITCH_CP)); assert(!cic_switch_release(&cp));
    assert(switch_begin(&a,MODEL_STATUS));
    switch_drain(&a);
    ready=0;
    for(unsigned i=0;i<sizeof(flags)/sizeof(flags[0]);++i) {
        *flags[i]=1; assert(!switch_toggle_transport(&a)); *flags[i]=0;
    }
    assert(switch_toggle_transport(&a) && transport_mode()==AA_MODE_USB);
    assert(!autoconnect_ready() && !transport_ready() && switch_transport_ready());
    assert(start_selected()!=0 && switch_begin(&a,MODEL_STATUS));
    enabled=0; assert(start_selected()!=0); enabled=1;
    assert(!start_selected() && call_mode==AA_MODE_USB);
    assert(!switch_toggle_transport(&a));
    assert(cic_switch_acquire(&cp,CIC_SWITCH_CP)==CIC_SWITCH_BUSY);
    switch_drain(&a);
    assert(switch_toggle_transport(&a) && transport_mode()==AA_MODE_WIRELESS);
    assert(!switch_transport_ready() && switch_begin(&a,MODEL_STATUS));
    backend=-1; switch_drain(&a); assert(g_switch_fault && !switch_toggle_transport(&a));
    backend=1; switch_drain(&a);
    assert(cic_switch_acquire(&cp,CIC_SWITCH_CP)==CIC_SWITCH_BUSY);
    return 0;
}
''')
    run(["cc", "-std=gnu99", '-DCIC_SWITCH_PATH="'+str(d/"radio")+'"', '-c','shared/cic_switch.c','-o',str(d/"gate.o")], cwd=root, check=True, timeout=30)
    run(["c++","-std=gnu++98","-DCIC_SINGLE_DONGLE", "-Ishared", "-Iaa/src/libcicaa",str(cpp),str(d/"gate.o"),'-o',str(d/'check')], cwd=root, check=True, timeout=30)
    run([str(d/'check')], cwd=root, check=True, timeout=30)
    print("PASS manual AA wireless/USB selection, cancellation, hold through 10 teardown flags, CP contention, release, uncertain latch")
