/* Compile with -Icpl/tests/tx_probe -Icpl/src/tx10ub and tx_usb.c, no libusb. */
#include <assert.h>
#define main tx_probe_main
#include "../../../tools/tx10ub/probe.c"
#undef main

enum scenario {
    MATCH, CHANGED_ID, SHORT_DEVICE, TIMEOUT, BAD_LENGTH, CHANGED_HEADER,
    BAD_ENDPOINT, SHORT_CONFIG, ABSENT, DUPLICATE, WRONG_SPEED, OPEN_ERROR,
    LIST_ERROR, INIT_ERROR
};

static enum scenario scenario;
static libusb_context context;
static libusb_device other, target, duplicate;
static libusb_device *devices[] = {&other, &target, &duplicate, NULL};
static libusb_device_handle handle;
static int inits, exits, frees, opens, closes, reads;

int libusb_init(libusb_context **ctx)
{
    ++inits;
    if (scenario == INIT_ERROR) return -1;
    *ctx = &context;
    return 0;
}

void libusb_exit(libusb_context *ctx)
{
    assert(ctx == &context);
    ++exits;
}

const char *libusb_error_name(int err)
{
    assert(err < 0);
    return "MOCK_ERROR";
}

ssize_t libusb_get_device_list(libusb_context *ctx, libusb_device ***list)
{
    assert(ctx == &context);
    if (scenario == LIST_ERROR) return -1;
    *list = devices;
    return scenario == DUPLICATE ? 3 : (scenario == ABSENT ? 1 : 2);
}

void libusb_free_device_list(libusb_device **list, int unref)
{
    assert(list == devices && unref == 1);
    ++frees;
}

int libusb_get_device_descriptor(libusb_device *dev, struct libusb_device_descriptor *d)
{
    d->idVendor = TX_USB_VID;
    d->idProduct = dev == &other ? TX_USB_PID + 1 : TX_USB_PID;
    return 0;
}

int libusb_get_device_speed(libusb_device *dev)
{
    assert(dev == &target);
    return scenario == WRONG_SPEED ? 2 : LIBUSB_SPEED_HIGH;
}

int libusb_open(libusb_device *dev, libusb_device_handle **h)
{
    assert(dev == &target);
    ++opens;
    if (scenario == OPEN_ERROR) return -1;
    *h = &handle;
    return 0;
}

void libusb_close(libusb_device_handle *h)
{
    assert(h == &handle);
    ++closes;
}

int libusb_get_descriptor(libusb_device_handle *h, uint8_t type, uint8_t index,
                          unsigned char *data, int len)
{
    assert(h == &handle && !index && opens == 1 && !closes && reads < 3);
    ++reads;
    if (reads == 1) {
        assert(type == LIBUSB_DT_DEVICE && len == (int)sizeof tx_usb_device_fixture);
        memcpy(data, tx_usb_device_fixture, len);
        if (scenario == CHANGED_ID) data[8] ^= 1;
        if (scenario == SHORT_DEVICE) return 8;
        if (scenario == TIMEOUT) return -7;
    } else {
        assert(type == LIBUSB_DT_CONFIG);
        assert(len == (reads == 2 ? 9 : (int)sizeof tx_usb_config_fixture));
        memcpy(data, tx_usb_config_fixture, len);
        if (scenario == BAD_LENGTH) data[3] = 0xff;
        if (reads == 3) {
            if (scenario == CHANGED_HEADER) data[6] ^= 1;
            if (scenario == BAD_ENDPOINT) data[len - 5] ^= 1;
            if (scenario == SHORT_CONFIG) return len - 1;
        }
    }
    return len;
}

static void check(enum scenario which, int result, int count)
{
    char *argv[] = {"probe", "--device", NULL};
    scenario = which;
    inits = exits = frees = opens = closes = reads = 0;
    assert(tx_probe_main(2, argv) == result);
    assert(inits == 1 && exits == (which != INIT_ERROR));
    assert(frees == (which != INIT_ERROR && which != LIST_ERROR));
    assert(opens == (count || which == OPEN_ERROR));
    assert(closes == !!count && reads == count);
}

int main(void)
{
    char *argv[] = {"probe", "--fixture", NULL};
    assert(tx_probe_main(2, argv) == PROBE_OK);
    assert(tx_probe_main(1, argv) == PROBE_USAGE);
    assert(!inits && !opens && !reads);
    check(MATCH, PROBE_OK, 3);
    check(CHANGED_ID, PROBE_REJECTED, 1);
    check(SHORT_DEVICE, PROBE_REJECTED, 1);
    check(TIMEOUT, PROBE_IO, 1);
    check(BAD_LENGTH, PROBE_REJECTED, 2);
    check(CHANGED_HEADER, PROBE_REJECTED, 3);
    check(BAD_ENDPOINT, PROBE_REJECTED, 3);
    check(SHORT_CONFIG, PROBE_REJECTED, 3);
    check(ABSENT, PROBE_ABSENT, 0);
    check(DUPLICATE, PROBE_REJECTED, 0);
    check(WRONG_SPEED, PROBE_REJECTED, 0);
    check(OPEN_ERROR, PROBE_IO, 0);
    check(LIST_ERROR, PROBE_IO, 0);
    check(INIT_ERROR, PROBE_IO, 0);
    puts("PASS TX10UB fake libusb probe, 14 device scenarios plus fixture and usage");
    return 0;
}
