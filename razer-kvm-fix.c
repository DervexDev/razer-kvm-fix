/*
 * razer-kvm-fix: puts a Razer Mouse Dock Pro and its mouse back in normal mode
 * on macOS, so the bindings saved on the mouse work after a KVM switch.
 *
 *   razer-kvm-fix status   show the current modes (changes nothing)
 *   razer-kvm-fix fix      set both to normal mode once
 *   razer-kvm-fix watch    keep running and fix them whenever the dock connects
 *
 * SPDX-License-Identifier: MIT
 */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define RAZER_VID 0x1532
#define DOCK_PID 0x00A4 /* Mouse Dock Pro; the mouse is reached through it */
#define REPORT_LEN 90
#define CMD_SET_MODE 0x04
#define CMD_GET_MODE 0x84
#define MODE_NORMAL 0

enum { DOCK, MOUSE };
enum { ERR_USB = -1, ERR_NO_REPLY = -2, ERR_ASLEEP = -3, ERR_REJECTED = -4 };

typedef IOUSBDeviceInterface182 **Device;

static const char *target_name(int target) { return target == DOCK ? "dock" : "mouse"; }

static const char *mode_name(int mode) {
    switch (mode) {
    case MODE_NORMAL: return "normal mode (onboard bindings work)";
    case 3: return "DRIVER mode (onboard bindings ignored)";
    case ERR_USB: return "USB request failed";
    case ERR_NO_REPLY: return "no reply";
    case ERR_ASLEEP: return "asleep or not connected";
    case ERR_REJECTED: return "command rejected";
    default: return "unknown mode";
    }
}

static void log_line(const char *what, const char *detail) {
    char stamp[32];
    time_t now = time(NULL);
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", localtime(&now));
    printf("%s  %s: %s\n", stamp, what, detail);
    fflush(stdout);
}

/* Dock and mouse share one USB device; the transaction id says which is meant. */
static void build_report(uint8_t r[REPORT_LEN], int target, uint8_t cmd, uint8_t mode) {
    static uint8_t seq = 0;
    seq = (uint8_t)(seq % 30 + 1);
    memset(r, 0, REPORT_LEN);
    r[1] = (uint8_t)((target == DOCK ? 0xE0 : 0x00) | seq);
    r[5] = 2; /* argument bytes */
    r[6] = 0; /* command class */
    r[7] = cmd;
    r[8] = mode;
    for (int i = 2; i < 88; i++) r[88] ^= r[i];
}

static IOReturn transfer(Device dev, uint8_t type, uint8_t request, uint8_t *buf) {
    IOUSBDevRequestTO r;
    memset(&r, 0, sizeof r);
    r.bmRequestType = type;
    r.bRequest = request;
    r.wValue = 0x0300; /* feature report 0 */
    r.wIndex = 0;      /* interface 0 */
    r.wLength = REPORT_LEN;
    r.pData = buf;
    r.noDataTimeout = 500;
    r.completionTimeout = 1000;
    return (*dev)->DeviceRequestTO(dev, &r);
}

/* Returns the mode byte from the reply, or a negative ERR_ value. */
static int send_command(Device dev, int target, uint8_t cmd, uint8_t mode) {
    uint8_t q[REPORT_LEN], a[REPORT_LEN];
    build_report(q, target, cmd, mode);
    if (transfer(dev, 0x21, 0x09, q) != kIOReturnSuccess) return ERR_USB;
    for (int i = 0; i < 20; i++) {
        usleep(50000);
        memset(a, 0, sizeof a);
        if (transfer(dev, 0xA1, 0x01, a) != kIOReturnSuccess) continue;
        if (a[1] != q[1] || a[6] != q[6] || a[7] != q[7]) continue; /* not our reply */
        if (a[0] < 2) continue;                                     /* still busy */
        if (a[0] == 2) return a[8];
        return a[0] == 4 ? ERR_ASLEEP : ERR_REJECTED;
    }
    return ERR_NO_REPLY;
}

static int get_mode(Device dev, int target) { return send_command(dev, target, CMD_GET_MODE, 0); }

/* Returns 1 once the target is confirmed to be in normal mode. */
static int make_normal(Device dev, int target) {
    int mode = get_mode(dev, target);
    if (mode == MODE_NORMAL) return 1;
    if (mode < 0) return 0;
    send_command(dev, target, CMD_SET_MODE, MODE_NORMAL);
    mode = get_mode(dev, target);
    log_line(target_name(target), mode == MODE_NORMAL ? "was in driver mode, now normal" : mode_name(mode));
    return mode == MODE_NORMAL;
}

/* ---- device discovery ---- */

static CFMutableDictionaryRef dock_matching(void) {
    CFMutableDictionaryRef match = IOServiceMatching("IOUSBHostDevice");
    int vid = RAZER_VID, pid = DOCK_PID;
    CFNumberRef v = CFNumberCreate(NULL, kCFNumberIntType, &vid);
    CFNumberRef p = CFNumberCreate(NULL, kCFNumberIntType, &pid);
    CFDictionarySetValue(match, CFSTR("idVendor"), v);
    CFDictionarySetValue(match, CFSTR("idProduct"), p);
    CFRelease(v);
    CFRelease(p);
    return match;
}

static Device open_dock(void) {
    io_service_t service = IOServiceGetMatchingService(MACH_PORT_NULL, dock_matching());
    if (service == IO_OBJECT_NULL) return NULL;

    IOCFPlugInInterface **plugin = NULL;
    SInt32 score = 0;
    Device dev = NULL;
    IOReturn kr = IOCreatePlugInInterfaceForService(service, kIOUSBDeviceUserClientTypeID,
                                                    kIOCFPlugInInterfaceID, &plugin, &score);
    IOObjectRelease(service);
    if (kr != kIOReturnSuccess || plugin == NULL) return NULL;
    (*plugin)->QueryInterface(plugin, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID182), (LPVOID *)&dev);
    IODestroyPlugInInterface(plugin);
    if (dev == NULL) return NULL;

    /* Control requests can still work if another program has it open, so carry on. */
    (*dev)->USBDeviceOpen(dev);
    return dev;
}

static void close_dock(Device dev) {
    (*dev)->USBDeviceClose(dev);
    (*dev)->Release(dev);
}

/* ---- watch: runs in the background, acts when the dock appears ---- */

static CFRunLoopTimerRef timer = NULL;
static int ticks, misses, confirmed;

static void stop_timer(void) {
    if (timer == NULL) return;
    CFRunLoopTimerInvalidate(timer);
    CFRelease(timer);
    timer = NULL;
}

static void on_tick(CFRunLoopTimerRef t, void *info) {
    (void)t;
    (void)info;
    /* The mouse may be asleep: try every 2 s for 2 minutes, then every 16 s. */
    if (++ticks > 60 && ticks % 8 != 0) return;
    Device dev = open_dock();
    if (dev == NULL) {
        if (++misses >= 5) stop_timer();
        return;
    }
    misses = 0;
    int dock_ok = make_normal(dev, DOCK);
    int mouse_ok = make_normal(dev, MOUSE);
    close_dock(dev);
    confirmed = (dock_ok && mouse_ok) ? confirmed + 1 : 0;
    if (confirmed >= 2) {
        log_line("ready", "dock and mouse are in normal mode");
        stop_timer();
    }
}

static void on_attach(void *ref, io_iterator_t iter) {
    (void)ref;
    int found = 0;
    for (io_service_t s = IOIteratorNext(iter); s != IO_OBJECT_NULL; s = IOIteratorNext(iter)) {
        found = 1;
        IOObjectRelease(s);
    }
    if (found == 0) return;
    log_line("dock", "connected");
    stop_timer();
    ticks = misses = confirmed = 0;
    timer = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + 1.0, 2.0, 0, 0, on_tick, NULL);
    CFRunLoopAddTimer(CFRunLoopGetCurrent(), timer, kCFRunLoopDefaultMode);
}

static int watch(void) {
    IONotificationPortRef port = IONotificationPortCreate(MACH_PORT_NULL);
    io_iterator_t iter = IO_OBJECT_NULL;
    CFRunLoopAddSource(CFRunLoopGetCurrent(), IONotificationPortGetRunLoopSource(port), kCFRunLoopDefaultMode);
    kern_return_t kr = IOServiceAddMatchingNotification(port, kIOFirstMatchNotification, dock_matching(),
                                                        on_attach, NULL, &iter);
    if (kr != KERN_SUCCESS) {
        log_line("error", "could not watch for USB devices");
        return 1;
    }
    on_attach(NULL, iter); /* handles a dock that is already here and arms the watch */
    CFRunLoopRun();
    return 0;
}

int main(int argc, char **argv) {
    const char *cmd = argc > 1 ? argv[1] : "status";
    if (strcmp(cmd, "watch") == 0) return watch();

    Device dev = open_dock();
    if (dev == NULL) {
        printf("Mouse Dock Pro not found on this Mac.\n");
        return 1;
    }
    int ok = 1;
    if (strcmp(cmd, "fix") == 0) {
        int dock_ok = make_normal(dev, DOCK);
        int mouse_ok = make_normal(dev, MOUSE);
        ok = dock_ok && mouse_ok;
    }
    printf("dock:  %s\n", mode_name(get_mode(dev, DOCK)));
    printf("mouse: %s\n", mode_name(get_mode(dev, MOUSE)));
    close_dock(dev);
    return ok ? 0 : 1;
}
