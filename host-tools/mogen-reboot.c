/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Bagroviy */
/* mogen-reboot: sync() + reboot(RB_AUTOBOOT) — безопасный ребут системы. */
#define _GNU_SOURCE
#include <unistd.h>
#include <sys/reboot.h>
#include <stdio.h>

int main(void) {
    sync();
    if (reboot(RB_AUTOBOOT) != 0) {
        perror("reboot");
        return 1;
    }
    return 0;
}
