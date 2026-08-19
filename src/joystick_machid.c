/*
 * macOS virtual joystick backend — IOHIDUserDevice.
 *
 * Creates a real virtual HID device in the kernel, so anything that reads
 * HID joysticks picks it up with no extra plumbing: Liftoff, other games,
 * and the usual controller test utilities. No kext and no DriverKit
 * extension involved, which keeps this buildable from source on Apple
 * Silicon without a signed driver bundle.
 *
 * Creating the device needs root — same story as /dev/uinput on Linux.
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <mach/mach_time.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/hidsystem/IOHIDUserDevice.h>

#include "joystick.h"
#include "hid_report.h"

struct joystick {
    IOHIDUserDeviceRef dev;
    uint8_t report[HID_REPORT_LEN];
    uint8_t last[HID_REPORT_LEN];
    int     primed;
};

static void dict_set_int(CFMutableDictionaryRef dict, const char *key, int value)
{
    CFNumberRef num = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &value);
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key,
                                              kCFStringEncodingUTF8);
    if (num && k)
        CFDictionarySetValue(dict, k, num);
    if (num) CFRelease(num);
    if (k)   CFRelease(k);
}

static void dict_set_str(CFMutableDictionaryRef dict, const char *key, const char *value)
{
    CFStringRef v = CFStringCreateWithCString(kCFAllocatorDefault, value,
                                              kCFStringEncodingUTF8);
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key,
                                              kCFStringEncodingUTF8);
    if (v && k)
        CFDictionarySetValue(dict, k, v);
    if (v) CFRelease(v);
    if (k) CFRelease(k);
}

joystick_t *joystick_open(void)
{
    CFMutableDictionaryRef props =
        CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
                                  &kCFTypeDictionaryKeyCallBacks,
                                  &kCFTypeDictionaryValueCallBacks);
    if (!props) {
        fprintf(stderr, "Failed to allocate HID device properties.\n");
        return NULL;
    }

    CFDataRef desc = CFDataCreate(kCFAllocatorDefault, hid_report_descriptor,
                                  (CFIndex)hid_report_descriptor_len);
    if (!desc) {
        CFRelease(props);
        fprintf(stderr, "Failed to allocate HID report descriptor.\n");
        return NULL;
    }
    CFDictionarySetValue(props, CFSTR(kIOHIDReportDescriptorKey), desc);
    CFRelease(desc);

    /* match the identity the uinput backend advertises */
    dict_set_str(props, kIOHIDTransportKey,   "Virtual");
    dict_set_str(props, kIOHIDManufacturerKey, "DJI");
    dict_set_str(props, kIOHIDProductKey,      "DJI RC RM330");
    dict_set_str(props, kIOHIDSerialNumberKey, "dji-rc-joystick");
    dict_set_int(props, kIOHIDVendorIDKey,      0x2CA3);
    dict_set_int(props, kIOHIDProductIDKey,     0x1023);
    dict_set_int(props, kIOHIDVersionNumberKey, 1);

    /* generic desktop / joystick, so it lands in the right place */
    dict_set_int(props, kIOHIDPrimaryUsagePageKey, 0x01);
    dict_set_int(props, kIOHIDPrimaryUsageKey,     0x04);

    IOHIDUserDeviceRef dev =
        IOHIDUserDeviceCreateWithProperties(kCFAllocatorDefault, props, 0);
    CFRelease(props);

    if (!dev) {
        fprintf(stderr, "Failed to create the virtual HID device.\n");
        if (geteuid() != 0)
            fprintf(stderr, "Creating one needs root — try again with sudo.\n");
        else
            fprintf(stderr,
                "Running as root but the kernel still refused. The HID resource\n"
                "may be restricted on this macOS build; the other modes (-t, -d,\n"
                "-V) still work and do not need a device.\n");
        return NULL;
    }

    joystick_t *js = calloc(1, sizeof(*js));
    if (!js) {
        CFRelease(dev);
        return NULL;
    }
    js->dev = dev;

    /*
     * Push one neutral report so the device shows up with sane values
     * before the RC sends anything.
     */
    IOHIDUserDeviceHandleReportWithTimeStamp(js->dev, mach_absolute_time(),
                                             js->report, HID_REPORT_LEN);
    return js;
}

void joystick_update(joystick_t *js, const rc_state_t *st)
{
    if (!js) return;

    hid_report_pack(js->report, st);

    /*
     * Axes and buttons share one report here, so buttons ride along for free
     * — but an unchanged report is pure overhead, and a HID device is meant
     * to report on change anyway. Skip it when nothing moved.
     */
    if (js->primed && memcmp(js->report, js->last, HID_REPORT_LEN) == 0)
        return;
    memcpy(js->last, js->report, HID_REPORT_LEN);
    js->primed = 1;

    IOReturn r = IOHIDUserDeviceHandleReportWithTimeStamp(js->dev,
                                                          mach_absolute_time(),
                                                          js->report, HID_REPORT_LEN);
    if (r != kIOReturnSuccess) {
        static int complained = 0;
        if (!complained) {
            fprintf(stderr, "\nHID report rejected (0x%08x); "
                            "the virtual device may have gone away.\n", r);
            complained = 1;
        }
    }
}

void joystick_close(joystick_t *js)
{
    if (!js) return;
    if (js->dev)
        CFRelease(js->dev);
    free(js);
}

const char *joystick_backend_name(void)
{
    return "IOHIDUserDevice";
}
