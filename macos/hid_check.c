/*
 * Checks whether this machine will let us create a virtual HID device.
 *
 * Apple gates IOHIDUserDevice behind the restricted entitlement
 * com.apple.developer.hid.virtual.device. This walks through the property
 * dictionaries and both creation entry points so you can tell a policy
 * refusal apart from a malformed request, which matters when a new macOS
 * release changes the rules.
 *
 * Build:  cmake --build build --target hid-check
 * Run:    sudo ./build/hid-check
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <unistd.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/hidsystem/IOHIDUserDevice.h>

/* exported by IOKit, but only the newer call is in the public header */
extern IOHIDUserDeviceRef IOHIDUserDeviceCreate(CFAllocatorRef, CFDictionaryRef);

/* the descriptor the driver actually publishes */
static const uint8_t kDesc[] = {
    0x05,0x01, 0x09,0x04, 0xA1,0x01,
      0x05,0x01, 0x09,0x01, 0xA1,0x00,
        0x09,0x30, 0x09,0x31, 0x09,0x33, 0x09,0x34, 0x09,0x32, 0x09,0x35,
        0x16,0x01,0x80, 0x26,0xFF,0x7F, 0x75,0x10, 0x95,0x06, 0x81,0x02,
      0xC0,
      0x09,0x36, 0x15,0x00, 0x25,0x02, 0x75,0x08, 0x95,0x01, 0x81,0x02,
      0x05,0x09, 0x19,0x01, 0x29,0x06, 0x15,0x00, 0x25,0x01,
      0x75,0x01, 0x95,0x06, 0x81,0x02, 0x75,0x01, 0x95,0x02, 0x81,0x03,
    0xC0
};

/* a trivial one, to rule out our descriptor being the problem */
static const uint8_t kTiny[] = {
    0x05,0x01, 0x09,0x04, 0xA1,0x01,
      0x05,0x09, 0x19,0x01, 0x29,0x08, 0x15,0x00, 0x25,0x01,
      0x75,0x01, 0x95,0x08, 0x81,0x02,
    0xC0
};

static void set_num(CFMutableDictionaryRef d, const char *k, int v)
{
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberIntType, &v);
    CFStringRef s = CFStringCreateWithCString(NULL, k, kCFStringEncodingUTF8);
    CFDictionarySetValue(d, s, n);
    CFRelease(n); CFRelease(s);
}

static void set_str(CFMutableDictionaryRef d, const char *k, const char *v)
{
    CFStringRef n = CFStringCreateWithCString(NULL, v, kCFStringEncodingUTF8);
    CFStringRef s = CFStringCreateWithCString(NULL, k, kCFStringEncodingUTF8);
    CFDictionarySetValue(d, s, n);
    CFRelease(n); CFRelease(s);
}

static int try_props(const char *label, CFDictionaryRef p)
{
    IOHIDUserDeviceRef a = IOHIDUserDeviceCreateWithProperties(NULL, p, 0);
    IOHIDUserDeviceRef b = a ? NULL : IOHIDUserDeviceCreate(NULL, p);
    printf("  %-40s  WithProperties=%-4s  legacy=%-4s\n", label,
           a ? "OK" : "null", a ? "-" : (b ? "OK" : "null"));
    if (a) { CFRelease(a); return 1; }
    if (b) { CFRelease(b); return 1; }
    return 0;
}

static CFMutableDictionaryRef new_dict(void)
{
    return CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
                                     &kCFTypeDictionaryValueCallBacks);
}

int main(void)
{
    printf("euid = %d%s\n\n", geteuid(),
           geteuid() ? "   (not root — rerun with sudo)" : "   (root)");

    /* 0 means the default port, and unlike kIOMainPortDefault it does not
       drag the deployment target up to macOS 12 */
    io_service_t svc = IOServiceGetMatchingService(MACH_PORT_NULL,
                           IOServiceMatching("IOHIDResource"));
    printf("IOHIDResource service : %s\n", svc ? "present" : "MISSING");
    if (svc) {
        io_connect_t conn = 0;
        IOReturn r = IOServiceOpen(svc, mach_task_self(), 0, &conn);
        printf("IOServiceOpen         : 0x%08x  %s\n", r,
               r == kIOReturnSuccess       ? "success" :
               r == kIOReturnNotPrivileged ? "not privileged (needs root)" :
               r == kIOReturnNotPermitted  ? "not permitted (entitlement)" :
               r == kIOReturnBadArgument   ? "bad argument" : "other");
        if (r == kIOReturnSuccess) IOServiceClose(conn);
        IOObjectRelease(svc);
    }

    CFDataRef full = CFDataCreate(NULL, kDesc, sizeof(kDesc));
    CFDataRef tiny = CFDataCreate(NULL, kTiny, sizeof(kTiny));
    int any = 0;

    printf("\nproperty dictionary variants:\n");

    CFMutableDictionaryRef p1 = new_dict();
    CFDictionarySetValue(p1, CFSTR(kIOHIDReportDescriptorKey), full);
    any |= try_props("descriptor only", p1);

    CFMutableDictionaryRef p2 = new_dict();
    CFDictionarySetValue(p2, CFSTR(kIOHIDReportDescriptorKey), tiny);
    any |= try_props("tiny 8-button descriptor only", p2);

    CFMutableDictionaryRef p3 = new_dict();
    CFDictionarySetValue(p3, CFSTR(kIOHIDReportDescriptorKey), full);
    set_str(p3, kIOHIDTransportKey, "Virtual");
    set_str(p3, kIOHIDProductKey, "DJI RC RM330");
    set_num(p3, kIOHIDVendorIDKey, 0x2CA3);
    set_num(p3, kIOHIDProductIDKey, 0x1023);
    any |= try_props("descriptor + ids", p3);

    CFMutableDictionaryRef p4 = new_dict();
    CFDictionarySetValue(p4, CFSTR(kIOHIDReportDescriptorKey), full);
    set_str(p4, kIOHIDTransportKey, "Virtual");
    set_str(p4, kIOHIDManufacturerKey, "DJI");
    set_str(p4, kIOHIDProductKey, "DJI RC RM330");
    set_str(p4, kIOHIDSerialNumberKey, "dji-rc-joystick");
    set_num(p4, kIOHIDVendorIDKey, 0x2CA3);
    set_num(p4, kIOHIDProductIDKey, 0x1023);
    set_num(p4, kIOHIDVersionNumberKey, 1);
    set_num(p4, kIOHIDPrimaryUsagePageKey, 0x01);
    set_num(p4, kIOHIDPrimaryUsageKey, 0x04);
    any |= try_props("full set (what the driver uses)", p4);

    CFRelease(p1); CFRelease(p2); CFRelease(p3); CFRelease(p4);
    CFRelease(full); CFRelease(tiny);

    if (any) {
        printf("\nAt least one variant worked — this machine can host the "
               "virtual joystick.\n");
        return 0;
    }
    printf("\nEvery variant was refused. Creation is gated on the\n"
           "com.apple.developer.hid.virtual.device entitlement; see the\n"
           "macOS section of the README for the two ways around it.\n");
    return 1;
}
