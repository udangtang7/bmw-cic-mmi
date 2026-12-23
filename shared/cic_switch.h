#ifndef CIC_SWITCH_H
#define CIC_SWITCH_H

/* C ABI for the two HMI modules. Keep OS headers out of the C++98 HMI.
 * One static ticket per plugin. Serialize operations on that ticket.
 * Other tickets can race in different threads / modules / processes. */
#ifdef __cplusplus
extern "C" {
#endif

enum { CIC_SWITCH_CP = 1, CIC_SWITCH_AA = 2, CIC_SWITCH_BUSY = 16 };
struct cic_switch_ticket {
    const struct cic_switch_ticket *owner;
    int fd;
    int pid;
    int mode;
};
#define CIC_SWITCH_TICKET_INIT { 0, -1, 0, 0 }

/* Zero on success, otherwise a positive errno. Release only after teardown.
 * held() tracks local responsibility, including failed releases. */
int cic_switch_acquire(struct cic_switch_ticket *ticket, int mode);
int cic_switch_release(struct cic_switch_ticket *ticket);
int cic_switch_held(const struct cic_switch_ticket *ticket);

#ifdef __cplusplus
}
#endif
#endif
