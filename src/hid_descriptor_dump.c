/*
 * Write the raw HID report descriptor to stdout.
 *
 * The USB gadget wants the same descriptor bytes that the driver reports
 * against, written into configfs. Copying them into the setup script by hand
 * would work right up until one side changed, so the script asks for them
 * instead and the two cannot drift apart.
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>

#include "hid_report.h"

int main(void)
{
    if (fwrite(hid_report_descriptor, 1, hid_report_descriptor_len, stdout)
            != hid_report_descriptor_len) {
        perror("write");
        return 1;
    }
    return 0;
}
