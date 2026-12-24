/*
 * TX10UB lab descriptor check for macOS/Linux. The only device requests
 * are standard IN GET_DESCRIPTOR for DEVICE and CONFIGURATION zero.
 * No strings, bus/port identifiers, interface claims or radio commands.
 */
#include <stdio.h>
#include <string.h>
#include <libusb.h>

#include "tx_usb.h"
#include "../../cpl/tests/tx_usb_fixture.h"

enum result {
    PROBE_OK = 0, PROBE_IO = 1, PROBE_ABSENT = 2,
    PROBE_REJECTED = 3, PROBE_USAGE = 64
};

static unsigned int le16(const uint8_t *p)
{
    return p[0] | ((unsigned int)p[1] << 8);
}

static int verify(const char *source, const uint8_t *device, size_t nd,
                  const uint8_t *config, size_t nc)
{
    struct tx_usb_layout layout;
    if (tx_usb_parse(device, nd, config, nc, &layout) != 0) {
        fprintf(stderr, "%s: malformed or unsupported 3625:010b descriptor layout.\n", source);
        return PROBE_REJECTED;
    }
    printf("%s: 3625:010b descriptor layout matches. HCI interface %u, WLAN interface %u.\n",
           source, (unsigned)layout.hci_if, (unsigned)layout.wlan_if);
    puts("Descriptor check only. Wi-Fi, Bluetooth and CIC operation are unverified.");
    return PROBE_OK;
}

static int read_descriptor(libusb_device_handle *handle, uint8_t type, uint8_t *buf, int len)
{
    int n = libusb_get_descriptor(handle, type, 0, buf, len);
    if (n < 0) {
        fprintf(stderr, "GET_DESCRIPTOR failed (%s).\n", libusb_error_name(n));
        return PROBE_IO;
    }
    if (n != len) {
        fputs("Incomplete USB descriptor.\n", stderr);
        return PROBE_REJECTED;
    }
    return PROBE_OK;
}

static int check_device(libusb_device_handle *handle)
{
    uint8_t dev[LIBUSB_DT_DEVICE_SIZE];
    uint8_t header[LIBUSB_DT_CONFIG_SIZE];
    /* The lab parser accepts a single known topology. Never size an
     * allocation or unbounded transfer from the device's wTotalLength. */
    uint8_t config[sizeof tx_usb_config_fixture];
    int rc = read_descriptor(handle, LIBUSB_DT_DEVICE, dev, sizeof dev);
    if (rc)
        return rc;
    if (dev[0] != sizeof dev || dev[1] != LIBUSB_DT_DEVICE ||
        le16(dev + 8) != TX_USB_VID || le16(dev + 10) != TX_USB_PID || dev[17] != 1) {
        fputs("Device changed or unexpected device descriptor.\n", stderr);
        return PROBE_REJECTED;
    }
    rc = read_descriptor(handle, LIBUSB_DT_CONFIG, header, sizeof header);
    if (rc)
        return rc;
    if (header[0] != sizeof header || header[1] != LIBUSB_DT_CONFIG ||
        le16(header + 2) != sizeof config) {
        fputs("Malformed or unsupported configuration header or length.\n", stderr);
        return PROBE_REJECTED;
    }
    rc = read_descriptor(handle, LIBUSB_DT_CONFIG, config, sizeof config);
    if (rc)
        return rc;
    if (memcmp(header, config, sizeof header)) {
        fputs("Configuration header changed between reads.\n", stderr);
        return PROBE_REJECTED;
    }
    return verify("Device", dev, sizeof dev, config, sizeof config);
}

static int probe(void)
{
    libusb_context *ctx = NULL;
    libusb_device **list = NULL;
    libusb_device *match = NULL;
    libusb_device_handle *handle = NULL;
    ssize_t i, n;
    int rc = PROBE_IO;
    int possible_storage = 0;
    int err = libusb_init(&ctx);
    if (err < 0) {
        fprintf(stderr, "libusb initialization failed (%s).\n", libusb_error_name(err));
        return PROBE_IO;
    }
    n = libusb_get_device_list(ctx, &list);
    if (n < 0) {
        fputs("USB enumeration failed.\n", stderr);
        goto done;
    }
    for (i = 0; i < n; ++i) {
        struct libusb_device_descriptor d;
        /* libusb's cached descriptors suffice to narrow the selection.
         * Never open an unrelated handle, and never choose between matches. */
        if (libusb_get_device_descriptor(list[i], &d) != 0)
            continue;
        /* Several Realtek adapters expose a driver disk with this shared
         * ID. It is only a hint. Never open it or request a mode switch. */
        if (d.idVendor == 0x0bda && d.idProduct == 0x1a2b)
            possible_storage = 1;
        if (d.idVendor != TX_USB_VID || d.idProduct != TX_USB_PID)
            continue;
        if (match) {
            fputs("Multiple 3625:010b devices. Attach only one to check it.\n", stderr);
            rc = PROBE_REJECTED;
            goto done;
        }
        match = list[i];
    }
    if (!match) {
        puts("No 3625:010b device detected. No hardware tested.");
        if (possible_storage)
            puts("Saw 0bda:1a2b (possible storage mode). This ID is not unique to TX10UB. "
                 "No storage device was opened or switched.");
        rc = PROBE_ABSENT;
        goto done;
    }
    if (libusb_get_device_speed(match) != LIBUSB_SPEED_HIGH) {
        fputs("Unsupported USB speed. This check requires high-speed USB 2.0.\n", stderr);
        rc = PROBE_REJECTED;
        goto done;
    }
    err = libusb_open(match, &handle);
    if (err < 0) {
        fprintf(stderr, "Cannot open 3625:010b for descriptor reads (%s).\n",
                libusb_error_name(err));
        goto done;
    }
    rc = check_device(handle);
    libusb_close(handle);
done:
    if (list)
        libusb_free_device_list(list, 1);
    libusb_exit(ctx);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--fixture"))
        return verify("Synthetic fixture", tx_usb_device_fixture, sizeof tx_usb_device_fixture,
                      tx_usb_config_fixture, sizeof tx_usb_config_fixture);
    if (argc == 2 && !strcmp(argv[1], "--device"))
        return probe();
    fputs("Usage: probe --fixture | --device\n", stderr);
    return PROBE_USAGE;
}
