#ifndef CICAA_RADIO_API_H
#define CICAA_RADIO_API_H
/* Exported only by the explicitly experimental QNX libcicaa build.
 * A trusted launcher supplies three distinct connected AF_UNIX fds in
 * HmiMain's process. Transfer happens only on return 0 (worker started);
 * caller retains all fds on busy/error. No auto-start or installer wiring.
 * The third fd provides 4096 independent fresh CSPRNG bytes for AA TLS.
 * Never use the same bytes as the radio service WPA2 entropy pool. */
int cicaa_start_wireless_fds(int control_fd,int projection_fd,int entropy_fd);
/* Cancels only pending wireless bootstrap; returns 1 if requested.
 * Established sessions retain the existing cicaa_input(ByeBye) path. */
int cicaa_cancel_wireless_pending(void);
#endif
