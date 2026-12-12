/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Bagroviy */
/* rb2: reboot в bootloader (RB_AUTOBOOT + LINUX_REBOOT_CMD_RESTART2 "bootloader"). */
#define _GNU_SOURCE
#include <unistd.h>
#include <sys/reboot.h>
#include <linux/reboot.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    sync();
    if (reboot(LINUX_REBOOT_CMD_RESTART2) != 0) {
        /* вариант через magic1 magic2 */
        if (reboot(LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
                   LINUX_REBOOT_CMD_RESTART2, "bootloader") != 0) {
            perror("reboot");
            return 1;
        }
    }
    return 0;
}
