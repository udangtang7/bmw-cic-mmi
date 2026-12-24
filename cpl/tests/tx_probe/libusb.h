/* The offline probe test exposes only enumeration and descriptor reads.
 * Any attempt to use an unrelated libusb operation must fail to link. */
#ifndef TX_PROBE_FAKE_LIBUSB_H
#define TX_PROBE_FAKE_LIBUSB_H
#include <stdint.h>
#include <sys/types.h>

#define LIBUSB_DT_DEVICE 1
#define LIBUSB_DT_CONFIG 2
#define LIBUSB_DT_DEVICE_SIZE 18
#define LIBUSB_DT_CONFIG_SIZE 9
#define LIBUSB_SPEED_HIGH 3

typedef struct { int unused; } libusb_context;
typedef struct { int unused; } libusb_device;
typedef struct { int unused; } libusb_device_handle;
struct libusb_device_descriptor { uint16_t idVendor, idProduct; };

int libusb_init(libusb_context **);
void libusb_exit(libusb_context *);
const char *libusb_error_name(int);
ssize_t libusb_get_device_list(libusb_context *, libusb_device ***);
void libusb_free_device_list(libusb_device **, int);
int libusb_get_device_descriptor(libusb_device *, struct libusb_device_descriptor *);
int libusb_get_device_speed(libusb_device *);
int libusb_open(libusb_device *, libusb_device_handle **);
void libusb_close(libusb_device_handle *);
int libusb_get_descriptor(libusb_device_handle *, uint8_t, uint8_t, unsigned char *, int);
#endif
