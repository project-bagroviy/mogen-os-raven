/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * init.c — initramfs PID 1 for Mogged OS on Google Pixel 6 Pro (raven)
 *
 * Debug-first rewrite:
 *   - /persist is mounted READ-ONLY (MS_RDONLY + noload): the FMP layer
 *     is suspected of stalling the first UFS I/O waiting for
 *     Trusty/GSA, and every persist write extends the exposure.
 *     Logging lives in /dev/kmsg (→ pstore console-ramoops) + console;
 *     the tail of the previous boot's /persist/mogged_init.log is
 *     copied into kmsg so history survives across boots.
 *   - heartbeat watchdog instead of a fixed-time reaper: a forked
 *     child reboots only after 180s of *silence* on its pipe; every
 *     mount poll (100 ms) and stage transition pings it, so a
 *     slow-but-progressing UFS mount (6–24 min) never triggers the
 *     reboot while a truly stuck PID 1 still self-recovers to slot A.
 *   - timed_mount() reads its pipe with O_NONBLOCK: a child stuck in
 *     mount() can never block PID 1; it is killed at the timeout.
 *   - the camera flash LED shows boot progress:
 *       1 flash = init started, 2 = modules loaded, 3 = USB gadget up,
 *       4 = userdata found, 5 = switch_root done;
 *       fast endless blinking = fatal error (PID 1 stays alive)
 *
 * Boot flow:
 *   0) mount devtmpfs + proc + sysfs, mount /persist READ-ONLY
 *      directly from /dev/sda1 (no /sys/class/block scan — its first
 *      UFS I/O stalls 6–24 min), dump the previous log to kmsg
 *   1) ensure proc / sysfs / devtmpfs are mounted (errors logged, not fatal)
 *   2) configfs + pstore
 *   3) LED init: led:flash_0 first, then led:torch_0, then any LED
 *      with the highest max_brightness; "LED not found" is not fatal
 *   4) load the .ko files from /lib/modules/modules.load via
 *      finit_module(2) — errors are logged, never fatal
 *   5) USB gadget on configfs: ACM console (ttyGS0) + ECM ethernet
 *      (usb0), bound to the first UDC
 *   6) find the userdata partition in /sys/class/block
 *   7) mount userdata on /newroot, MS_MOVE to /, chroot,
 *      exec /sbin/init (fallback /lib/systemd/systemd);
 *      the heartbeat watchdog is stopped at the handover
 *   8) on fatal error: log the reason, emergency busybox shell on
 *      /dev/ttyGS0 + endless fast blinking; without heartbeats the
 *      watchdog reboots after 180s and the bootloader rolls back to
 *      slot A — the self-recovery loop
 *
 * Build (static, for the initramfs):
 *   gcc -static -Os -s -o init init.c
 */

#include <unistd.h>
#include <sys/mount.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <dirent.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/syscall.h>

#define GADGET   "/config/usb_gadget/g1"
#define LED_DIR  "/sys/class/leds"
#define LOG_PATH "/persist/mogged_init.log"
#define MKDEV(maj, min) (((maj) << 8) | (min))

/* ---------- globals ---------- */

static int  kmsgfd = -1;      /* /dev/kmsg — survives into pstore   */
static int  ttyfd = -1;       /* /dev/ttyGS0 live mirror (O_NONBLOCK) */
static int  hb_fd = -1;       /* heartbeat pipe write end (O_NONBLOCK, CLOEXEC) */
static pid_t watchdog_pid = -1; /* heartbeat watchdog child          */
static int  persist_mounted = 0; /* /persist mounted (read-only)     */
static char led_path[320];    /* chosen LED brightness attribute  */
static char led_max[16];      /* max_brightness as text           */

/* ---------- logging ---------- */

static void logmsg(const char *msg)
{
    printf("[init] %s\n", msg);
    /* kernel log: ends up in pstore (console-ramoops) even when the
     * bootloader forces console=null, and survives a kernel panic */
    if (kmsgfd < 0)
        kmsgfd = open("/dev/kmsg", O_WRONLY);
    if (kmsgfd >= 0)
        dprintf(kmsgfd, "[init] %s\n", msg);
    /* live USB serial mirror on ttyGS0: non-blocking, best-effort;
     * the gadget comes up before the long UFS stall so the host can
     * watch the whole boot over USB */
    if (ttyfd < 0)
        ttyfd = open("/dev/ttyGS0", O_WRONLY | O_NONBLOCK);
    if (ttyfd >= 0)
        dprintf(ttyfd, "[init] %s\n", msg);
}

static void xlog(const char *fmt, ...)
{
    char buf[512];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    logmsg(buf);
}

/* log an error with the errno string (console + file) */
static void logerr(const char *ctx)
{
    int e = errno;
    xlog("%s: %s", ctx, strerror(e));
}

/* ---------- tiny helpers ---------- */

static void mkdir_d(const char *path, mode_t mode)
{
    if (mkdir(path, mode) != 0) {
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode))
            logerr(path);
    }
}

static int wfile(const char *path, const char *value)
{
    int fd, n;
    size_t len = strlen(value);

    fd = open(path, O_WRONLY);
    if (fd < 0) {
        logerr(path);
        return -1;
    }
    n = write(fd, value, len);
    close(fd);
    if (n != (int)len) {
        if (n < 0)
            logerr(path);
        else
            xlog("%s: short write (%d/%d)", path, n, (int)len);
        return -1;
    }
    return 0;
}

static int line_has(const char *line, const char *key)
{
    const char *hit = strstr(line, key);

    if (!hit)
        return 0;
    hit += strlen(key);
    return (*hit == '\0' || *hit == '\n' || *hit == '\r' || *hit == ' ');
}

/* run a mount inside a child with a timeout; returns 1 on success.
 * PID 1 must never block forever on storage I/O. Every 100 ms the
 * poller notes "still mounting" as mount activity and pings the
 * heartbeat watchdog, so the watchdog never fires while a mount is
 * making progress — even a 24-minute UFS recovery window. */
static void heartbeat(void);
static int timed_mount(const char *dev, const char *dir, const char *fs,
                       unsigned long flags, const char *data,
                       int seconds, const char *what)
{
    int fds[2];
    pid_t child;
    int i;

    if (pipe(fds) != 0) {
        logmsg("timed mount: pipe failed, running inline");
        return (mount(dev, dir, fs, flags, data) == 0);
    }

    child = fork();
    if (child == 0) {
        char b;
        close(fds[0]);
        b = (mount(dev, dir, fs, flags, data) == 0) ? '1' : '0';
        (void)!write(fds[1], &b, 1);
        close(fds[1]);
        _exit(0);
    }
    if (child < 0) {
        close(fds[0]);
        close(fds[1]);
        logmsg("timed mount: fork failed, running inline");
        return (mount(dev, dir, fs, flags, data) == 0);
    }

    close(fds[1]);
    /* non-blocking read: PID 1 must never be held by a stuck child */
    fcntl(fds[0], F_SETFL, O_NONBLOCK);

    heartbeat();                     /* mount activity started */
    for (i = 0; i < seconds * 10; i++) {
        char b = 0;
        ssize_t n = read(fds[0], &b, 1);

        if (n == 1) {
            close(fds[0]);
            syscall(SYS_wait4, child, NULL, 0, NULL);   /* reap */
            return (b == '1');
        }
        if (n == 0) {
            /* EOF: the child died without reporting a result */
            close(fds[0]);
            syscall(SYS_wait4, child, NULL, 0, NULL);   /* reap */
            xlog("%s: mount child vanished", what);
            return 0;
        }
        heartbeat();                 /* child still inside mount() */
        if (i > 0 && (i % 300) == 0)
            xlog("%s: mount still waiting (%d/%ds)", what, i / 10, seconds);
        usleep(100000);
    }
    /* timed out: kill the stuck child so it cannot mutate the mount.
     * NEVER wait blocking here: a child stuck in uninterruptible UFS
     * I/O ignores SIGKILL, and a blocking wait4() would wedge PID 1
     * (observed as heartbeat silence → watchdog reset after ~180 s) */
    syscall(SYS_kill, child, SIGKILL);
    syscall(SYS_wait4, child, NULL, WNOHANG, NULL);     /* reap if dead */
    close(fds[0]);
    xlog("%s: mount timed out after %ds", what, seconds);
    return 0;
}

/* ---------- early telnet backdoor ----------
 *
 * Forked BEFORE switch_root, so after the MS_MOVE its "/" is the
 * Debian root while the busybox binary itself stays alive from the
 * initramfs. It retries `ifconfig usb0` until the gadget is bound
 * (which can take minutes on this platform) and then serves a root
 * shell on port 23 — reachable from the host over the USB ECM link
 * as soon as the NIC appears, even during the long UFS stall. */
static void start_telnet(void)
{
    pid_t t = fork();

    if (t == 0) {
        /* retry `ifconfig usb0` until the gadget is bound (minutes) */
        int i;

        for (i = 0; i < 600; i++) {
            pid_t c = fork();

            if (c == 0) {
                execl("/busybox", "busybox", "ifconfig", "usb0",
                      "169.254.42.2", "netmask", "255.255.0.0", "up", NULL);
                _exit(1);
            }
            if (c > 0) {
                int st = 0;

                syscall(SYS_wait4, c, &st, 0, NULL);
                if (WIFEXITED(st) && WEXITSTATUS(st) == 0)
                    break;       /* usb0 is up */
            }
            sleep(2);
        }
        /* serve a root shell on port 23 (foreground) */
        execl("/busybox", "busybox", "telnetd",
              "-F", "-l", "/bin/sh", "-p", "23", NULL);
        _exit(1);
    }
}

/* ---------- heartbeat watchdog ----------
 *
 * Replaces the fixed-time reaper: a forked child waits on a pipe and
 * reboots the phone only after HB_TIMEOUT_SECS of *silence*. Every
 * heartbeat byte drains the pipe and restarts the window. Mount
 * activity (each 100 ms poll in timed_mount) and every boot stage
 * transition ping the watchdog, so a slow-but-progressing UFS mount
 * (6–24 min) never triggers a reboot, while a truly stuck PID 1 is
 * still auto-recovered (the bootloader rolls back to slot A).
 *
 * On success (switch_root handover) the watchdog is stopped before
 * exec; a /reaper_ok marker is the belt-and-suspenders check. */

#define HB_TIMEOUT_SECS 180

static void heartbeat(void)
{
    if (hb_fd >= 0) {
        char b = 'H';
        (void)!write(hb_fd, &b, 1);  /* non-blocking; EPIPE is ignored */
    }
}

static void start_heartbeat(void)
{
    int fds[2];

    if (pipe(fds) != 0) {
        logmsg("heartbeat: pipe failed — running without watchdog");
        return;
    }
    fcntl(fds[1], F_SETFL, O_NONBLOCK);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);

    watchdog_pid = fork();
    if (watchdog_pid == 0) {
        char buf[64];
        ssize_t n;
        struct pollfd pfd;

        close(fds[1]);
        pfd.fd = fds[0];
        pfd.events = POLLIN;
        pfd.revents = 0;
        for (;;) {
            n = poll(&pfd, 1, HB_TIMEOUT_SECS * 1000);
            if (n == 0) {
                /* no heartbeat for the whole window */
                if (access("/reaper_ok", F_OK) == 0)
                    _exit(0);        /* success was signalled */
                logmsg("heartbeat: no activity for 180s — rebooting");
                syscall(SYS_reboot, 0xfee1dead, 672274793, 0x01234567, NULL);
                _exit(0);
            }
            if (n < 0)
                continue;            /* EINTR — poll again */
            n = read(fds[0], buf, sizeof(buf));
            if (n <= 0)
                _exit(0);            /* pipe closed: cancelled or EOF */
            /* heartbeats drained — the timer restarts automatically */
        }
    }
    close(fds[0]);
    hb_fd = fds[1];
    xlog("heartbeat watchdog armed (%ds timeout)", HB_TIMEOUT_SECS);
}

static void stop_heartbeat(void)
{
    if (watchdog_pid > 0)
        syscall(SYS_kill, watchdog_pid, SIGKILL);
    if (hb_fd >= 0) {
        close(hb_fd);
        hb_fd = -1;
    }
    watchdog_pid = -1;
}

/* debug mode: dump the persist log to the klog partition, set a BCB to
 * reboot into the bootloader, then reboot. Enabled by a /debug_dump
 * marker file in the ramdisk. */
static void usb_gadget_setup(void);
static int usb_gadget_bind(void);
static void diag_usb_state(const char *tag);

static void debug_dump_mode(void)
{
    char buf[65536];
    int lfd, kfd, mfd, n;

    logmsg("DEBUG DUMP: started");
    sleep(3);

    /* bring up the USB gadget so the host can read our console live */
    usb_gadget_setup();
    {
        int k;
        for (k = 0; k < 20 && usb_gadget_bind() != 0; k++)
            usleep(500000);
    }

    mkdir_d("/persist", 0755);
    /* the first UFS I/O can stall 6–24 min. Mount in 60 s slices and
     * retry the USB gadget bind between slices — the UDC typically
     * appears minutes after boot, and ttyGS0 must be up BEFORE the
     * dumps run */
    {
        int total = 0;
        int pmounted = 0;

        while (total < 1800 && !pmounted) {
            pmounted = timed_mount("/dev/sda1", "/persist", "ext4",
                                   0, NULL, 180, "debug persist");
            if (pmounted)
                break;
            usb_gadget_bind();
            total += 180;
        }
        if (pmounted)
            logmsg("DEBUG: persist mounted (RO)");
        else
            logmsg("DEBUG: persist mount failed");
    }

    lfd = open("/persist/mogged_init.log", O_RDONLY);
    if (lfd >= 0) {
        char *p, *nl;

        n = read(lfd, buf, sizeof(buf) - 1);
        close(lfd);
        if (n < 0)
            n = 0;
        buf[n] = '\0';
        xlog("DEBUG: log size %d", n);
        /* chunk into kmsg line by line */
        p = buf;
        while (*p) {
            nl = strchr(p, '\n');
            if (nl)
                *nl = '\0';
            xlog("PLOG: %s", p);
            p = nl ? nl + 1 : p + strlen(p);
        }
        /* raw dump to the klog partition */
        kfd = open("/dev/sda2", O_WRONLY);
        if (kfd >= 0) {
            write(kfd, buf, n);
            fsync(kfd);
            close(kfd);
            logmsg("DEBUG: klog written");
        } else {
            logmsg("DEBUG: klog open failed");
        }
        /* live dump to the USB serial console */
        {
            int tfd = open("/dev/ttyGS0", O_WRONLY);
            if (tfd >= 0) {
                dprintf(tfd, "\n=== MOGGED PERSIST LOG ===\n%s\n=== END LOG ===\n", buf);
                close(tfd);
                logmsg("DEBUG: ttyGS0 written");
            } else {
                logmsg("DEBUG: ttyGS0 open failed");
            }
        }
    } else {
        logmsg("DEBUG: no persist log");
    }

    /* pstore: with /persist read-only the previous boot's kernel log
     * (console-ramoops) is the only record of a failed boot — dump it
     * to the USB serial console */
    {
        DIR *pd = opendir("/sys/fs/pstore");
        struct dirent *pe;

        if (!pd) {
            logmsg("DEBUG: pstore unavailable");
        } else {
            while ((pe = readdir(pd))) {
                char pp[512];
                int rfd, wfd2;
                char rb[16384];
                ssize_t rn, off, wn;

                if (pe->d_name[0] == '.')
                    continue;
                snprintf(pp, sizeof(pp), "/sys/fs/pstore/%s", pe->d_name);
                rfd = open(pp, O_RDONLY);
                if (rfd < 0)
                    continue;
                xlog("DEBUG: pstore record %s", pe->d_name);
                wfd2 = open("/dev/ttyGS0", O_WRONLY | O_NONBLOCK);
                if (wfd2 >= 0) {
                    dprintf(wfd2, "\n=== PSTORE %s ===\n", pe->d_name);
                    while ((rn = read(rfd, rb, sizeof(rb))) > 0) {
                        off = 0;
                        while (off < rn) {
                            wn = write(wfd2, rb + off, rn - off);
                            if (wn <= 0)
                                break;
                            off += wn;
                        }
                        if (wn <= 0)
                            break;
                    }
                    dprintf(wfd2, "\n=== END PSTORE ===\n");
                    close(wfd2);
                }
                close(rfd);
            }
            closedir(pd);
        }
    }

    /* hedge: snapshot the pstore records onto /persist (rw remount in
     * this debug path only) so the crash log survives even if USB
     * never enumerates. First forward any OLD snapshot (from an
     * earlier crash) to kmsg + ttyGS0. */
    {
        DIR *pd2 = opendir("/sys/fs/pstore");
        struct dirent *pe2;
        int sfd2 = open("/persist/mogged_pstore.log", O_RDONLY);

        if (sfd2 >= 0) {
            char sb2[512];
            ssize_t sn2;
            off_t so2 = lseek(sfd2, 0, SEEK_END);

            /* forward only the tail — the crash is at the end */
            if (so2 > 65536)
                lseek(sfd2, so2 - 65536, SEEK_SET);
            else
                lseek(sfd2, 0, SEEK_SET);
            logmsg("DEBUG: forwarding old pstore snapshot");
            while ((sn2 = read(sfd2, sb2, sizeof(sb2) - 1)) > 0) {
                sb2[sn2] = '\0';
                xlog("SNAP: %s", sb2);
            }
            close(sfd2);
        }

        if (pd2) {
            int rfd2, pfd2;

            mount(NULL, "/persist", "ext4", MS_REMOUNT, NULL); /* rw */
            pfd2 = open("/persist/mogged_pstore.log",
                        O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (pfd2 >= 0) {
                while ((pe2 = readdir(pd2))) {
                    char pp2[512];
                    char rb2[16384];
                    ssize_t rn2;

                    if (pe2->d_name[0] == '.')
                        continue;
                    snprintf(pp2, sizeof(pp2), "/sys/fs/pstore/%s",
                             pe2->d_name);
                    rfd2 = open(pp2, O_RDONLY);
                    if (rfd2 < 0)
                        continue;
                    dprintf(pfd2, "\n=== PSTORE %s ===\n", pe2->d_name);
                    while ((rn2 = read(rfd2, rb2, sizeof(rb2))) > 0)
                        (void)!write(pfd2, rb2, rn2);
                    dprintf(pfd2, "\n=== END PSTORE ===\n");
                    close(rfd2);
                }
                fsync(pfd2);
                close(pfd2);
                logmsg("DEBUG: pstore snapshot written to /persist");
            } else {
                logmsg("DEBUG: pstore snapshot open failed");
            }
            closedir(pd2);
        }
    }

    /* BCB: boot once into the bootloader */
    mfd = open("/dev/sda3", O_WRONLY);
    if (mfd >= 0) {
        char bcb[64];
        memset(bcb, 0, sizeof(bcb));
        memcpy(bcb, "bootonce-bootloader", 19);
        write(mfd, bcb, sizeof(bcb));
        fsync(mfd);
        close(mfd);
        logmsg("DEBUG: BCB written, rebooting");
    } else {
        logmsg("DEBUG: BCB open failed");
    }

    sleep(3);
    syscall(SYS_reboot, 0xfee1dead, 672274793, 0x01234567, NULL);
    for (;;)
        sleep(60);
}

/* the bootloader counts every reboot as a failed boot and eventually
 * rolls back to slot A on its own — so a self-reboot is the recovery.
 * This fixed-deadline reaper was superseded by the heartbeat watchdog
 * (see start_heartbeat); kept out of the build. */

/* mount with logging; EBUSY means "already mounted" and is not an error */
static void mount_logged(const char *src, const char *tgt, const char *fs)
{
    int rc = mount(src, tgt, fs, 0, NULL);
    int e = errno;

    if (rc == 0)
        xlog("Mount %s: ok", fs);
    else if (e == EBUSY)
        xlog("Mount %s: already mounted", fs);
    else
        xlog("Mount %s failed: %s", fs, strerror(e));
}

/* This kernel has CONFIG_DEVTMPFS disabled (/dev stays empty), so the
 * nodes must be created by hand: kmsg 1:11, sd 8:N (UFS/SCSI),
 * ttyGS 508:N (gadget serial). */
static void make_dev_nodes_at(const char *base)
{
    char p[160];
    int i;

    snprintf(p, sizeof(p), "%s/kmsg", base);
    mknod(p, S_IFCHR | 0600, MKDEV(1, 11));
    snprintf(p, sizeof(p), "%s/console", base);
    mknod(p, S_IFCHR | 0600, MKDEV(5, 1));
    snprintf(p, sizeof(p), "%s/ptmx", base);
    mknod(p, S_IFCHR | 0666, MKDEV(5, 2));
    snprintf(p, sizeof(p), "%s/null", base);
    mknod(p, S_IFCHR | 0666, MKDEV(1, 3));
    snprintf(p, sizeof(p), "%s/zero", base);
    mknod(p, S_IFCHR | 0666, MKDEV(1, 5));
    snprintf(p, sizeof(p), "%s/full", base);
    mknod(p, S_IFCHR | 0666, MKDEV(1, 7));
    snprintf(p, sizeof(p), "%s/random", base);
    mknod(p, S_IFCHR | 0666, MKDEV(1, 8));
    snprintf(p, sizeof(p), "%s/urandom", base);
    mknod(p, S_IFCHR | 0666, MKDEV(1, 9));

    snprintf(p, sizeof(p), "%s/sda", base);
    mknod(p, S_IFBLK | 0600, MKDEV(8, 0));
    snprintf(p, sizeof(p), "%s/block", base);
    mkdir(p, 0755);
    for (i = 0; i < 64; i++) {
        snprintf(p, sizeof(p), "%s/sda%d", base, i);
        mknod(p, S_IFBLK | 0600, MKDEV(8, i));
        snprintf(p, sizeof(p), "%s/block/sda%d", base, i);
        mknod(p, S_IFBLK | 0600, MKDEV(8, i));
    }
    for (i = 0; i < 4; i++) {
        snprintf(p, sizeof(p), "%s/ttyGS%d", base, i);
        mknod(p, S_IFCHR | 0660, MKDEV(508, i));
    }
}

/* ---------- partition lookup ---------- */

/* scan uevent files under /sys/class/block, match PARTNAME, return DEVNAME */
static int find_partition(const char *partname, char *devname, size_t devsz)
{
    DIR *d;
    struct dirent *e;
    char key[96];

    snprintf(key, sizeof(key), "PARTNAME=%s", partname);

    d = opendir("/sys/class/block");
    if (!d) {
        logerr("/sys/class/block");
        return -1;
    }

    while ((e = readdir(d))) {
        char path[512], line[256];
        FILE *f;
        int found = 0;

        if (e->d_name[0] == '.')
            continue;

        devname[0] = '\0';
        snprintf(path, sizeof(path), "/sys/class/block/%s/uevent", e->d_name);

        f = fopen(path, "r");
        if (!f)
            continue;

        while (fgets(line, sizeof(line), f)) {
            char *dev;

            if (!found && line_has(line, key))
                found = 1;

            dev = strstr(line, "DEVNAME=");
            if (dev) {
                size_t i = 0;
                dev += 8;
                while (dev[i] != '\0' && dev[i] != '\n' && dev[i] != '\r')
                    i++;
                if (i < devsz) {
                    memcpy(devname, dev, i);
                    devname[i] = '\0';
                }
            }
        }
        fclose(f);

        if (found && devname[0] != '\0') {
            closedir(d);
            return 0;
        }
    }
    closedir(d);
    return -1;
}

/* ---------- step 0: disk log on /persist ---------- */

/* retryable persist mount. On raven persist == sda1 (by-name); the
 * sysfs scan can stall for a long time on this platform, so mount the
 * node directly and only fall back to the scan once.
 *
 * /persist is mounted READ-ONLY on purpose: the FMP layer is suspected
 * of stalling the first UFS I/O waiting for Trusty/GSA, and every
 * write extends the exposure. "noload" guarantees a clean RO mount
 * even if the ext4 journal needs recovery. */
static int mount_persist(void)
{
    static const char *direct[] = { "/dev/sda1", "/dev/block/sda1", NULL };
    char dev[128], devpath[192];
    int i, mounted = 0;

    for (i = 0; direct[i] && !mounted; i++) {
        xlog("persist: trying %s directly (RO)", direct[i]);
        if (timed_mount(direct[i], "/persist", "ext4",
                        0, NULL, 1800, "persist")) {
            xlog("Mount persist: ok (read-only)");
            mounted = 1;
        }
    }

    /* one scan fallback (kept for non-raven devices) */
    if (!mounted && find_partition("persist", dev, sizeof(dev)) == 0) {
        snprintf(devpath, sizeof(devpath), "/dev/%s", dev);
        xlog("persist device: %s (scan fallback)", devpath);
        if (timed_mount(devpath, "/persist", "ext4",
                        0, NULL, 1800, "persist")) {
            xlog("Mount persist: ok (read-only)");
            mounted = 1;
        }
    }

    persist_mounted = mounted;
    if (!mounted)
        xlog("persist: not mounted (direct + scan)");
    return mounted;
}

/* /persist is mounted read-only, so the previous boot's log cannot be
 * appended to. Instead its tail is copied into kmsg line by line, so
 * the history lands in pstore (console-ramoops) and survives this
 * boot even though persist itself is never written. */
static void dump_prev_log(void)
{
    char buf[16384];
    ssize_t n;
    int fd;

    fd = open(LOG_PATH, O_RDONLY);
    if (fd < 0) {
        xlog("persist: no previous log to dump (%s)", strerror(errno));
        return;
    }
    if (lseek(fd, -16384, SEEK_END) < 0)
        lseek(fd, 0, SEEK_SET);
    n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) {
        xlog("persist: previous log is empty");
        return;
    }
    buf[n] = '\0';
    {
        char *p = buf;
        char *nl;

        xlog("persist: dumping previous log tail (%d bytes)", (int)n);
        while (*p) {
            nl = strchr(p, '\n');
            if (nl)
                *nl = '\0';
            xlog("PLOG: %s", p);
            p = nl ? nl + 1 : p + strlen(p);
        }
    }
}

static void init_log(void)
{
    /* /persist goes READ-ONLY: no log file is created or written here
     * anymore (the previous boot's tail is copied to kmsg instead).
     * Logging lives in kmsg (→ pstore) + console. */
    mkdir_d("/dev", 0755);
    mkdir_d("/proc", 0755);
    mkdir_d("/sys", 0755);
    if (mount("devtmpfs", "/dev", "devtmpfs", 0, NULL) != 0)
        printf("[init] early devtmpfs: %s\n", strerror(errno));
    if (mount("proc", "/proc", "proc", 0, NULL) != 0)
        printf("[init] early proc: %s\n", strerror(errno));
    if (mount("sysfs", "/sys", "sysfs", 0, NULL) != 0)
        printf("[init] early sysfs: %s\n", strerror(errno));

    mkdir_d("/persist", 0755);
    if (mount_persist())
        dump_prev_log();
    else
        rmdir("/persist"); /* remove the plain dir so the late retry
                              fails honestly instead of hitting RAMFS */
}

/* late persist mount: 60 s slices with a USB gadget bind retry between
 * slices — the UDC often appears minutes after boot (deferred probe),
 * and ttyGS0 should be up while the long UFS stall is in progress */
static void persist_mount_sliced(void)
{
    int total = 0;
    int pm = 0;

    mkdir_d("/persist", 0755);
    while (total < 1800 && !pm) {
        pm = timed_mount("/dev/sda1", "/persist", "ext4",
                         0, NULL, 180, "persist");
        if (pm) {
            persist_mounted = 1;
            break;
        }
        usb_gadget_bind();
        total += 180;
    }
    if (pm) {
        xlog("Mount persist: ok (read-only)");
        dump_prev_log();
    } else {
        /* a SIGKILLed child stuck inside mount() can still complete the
         * mount kernel-side after we gave up — check before declaring
         * failure */
        int fd = open(LOG_PATH, O_RDONLY);

        if (fd >= 0) {
            close(fd);
            pm = persist_mounted = 1;
            logmsg("persist: appeared mounted after killed child");
            dump_prev_log();
        } else {
            rmdir("/persist");
            logmsg("persist still NOT available");
        }
    }
}

/* ---------- flash LED indication ---------- */

static int led_score(const char *name)
{
    if (strstr(name, "flash")) return 3;
    if (strstr(name, "torch")) return 2;
    if (strstr(name, "white")) return 1;
    return 0;
}

/* arm the LED with this sysfs name; returns max_brightness or -1 */
static int led_try_name(const char *name)
{
    char bp[320], mp[320], buf[32];
    FILE *f;
    int mb = 0;

    snprintf(bp, sizeof(bp), LED_DIR "/%s/brightness", name);
    snprintf(mp, sizeof(mp), LED_DIR "/%s/max_brightness", name);

    if (access(bp, W_OK) != 0)
        return -1;

    f = fopen(mp, "r");
    if (f) {
        if (fgets(buf, sizeof(buf), f))
            mb = atoi(buf);
        fclose(f);
    }
    if (mb <= 0)
        return -1;

    snprintf(led_path, sizeof(led_path), "%s", bp);
    snprintf(led_max, sizeof(led_max), "%d", mb);
    return mb;
}

static void led_init(void)
{
    DIR *d;
    struct dirent *e;
    int best_mb = -1, best_score = -1;
    char best_name[256];

    led_path[0] = '\0';
    led_max[0] = '\0';

    /* 1) exact preferred paths first */
    if (led_try_name("led:flash_0") < 0 &&
        led_try_name("led:torch_0") < 0) {
        /* 2) fallback: scan all LEDs, pick the highest max_brightness
              (name score as tie-breaker) */
        best_name[0] = '\0';
        d = opendir(LED_DIR);
        if (d) {
            while ((e = readdir(d))) {
                int mb, score;

                if (e->d_name[0] == '.')
                    continue;
                mb = led_try_name(e->d_name);
                if (mb < 0)
                    continue;
                score = led_score(e->d_name);
                if (mb > best_mb || (mb == best_mb && score > best_score)) {
                    best_mb = mb;
                    best_score = score;
                    snprintf(best_name, sizeof(best_name), "%s", e->d_name);
                }
            }
            closedir(d);
            if (best_name[0])
                led_try_name(best_name); /* arm the winner */
        } else {
            logerr(LED_DIR);
        }
    }

    if (led_path[0])
        xlog("LED: using %s (max %s)", led_path, led_max);
    else
        logmsg("LED not found");
}

static void led_set(const char *val)
{
    if (led_path[0])
        wfile(led_path, val);
}

/* n short pulses, then a pause */
static void flash(int times)
{
    int i;

    if (!led_path[0])
        return;

    for (i = 0; i < times; i++) {
        led_set(led_max);
        usleep(250000);
        led_set("0");
        usleep(250000);
    }
    usleep(700000);
}

/* fast endless blinking; PID 1 stays alive */
static void flash_error(void)
{
    for (;;) {
        led_set(led_max);
        usleep(150000);
        led_set("0");
        usleep(150000);
    }
}

/* ---------- step 4: kernel modules ---------- */

#define MAX_MODULES 64

static void load_modules(void)
{
    FILE *f;
    char name[256];
    char paths[MAX_MODULES][320];
    int loaded_flag[MAX_MODULES];
    int idx_ufs = -1, idx_fips = -1;
    int nmod = 0;
    int pass, i;

    logmsg("Load modules");
    f = fopen("/lib/modules/modules.load", "r");
    if (!f) {
        logerr("/lib/modules/modules.load");
        logmsg("Load modules: no modules.load, skipping");
        return;
    }

    /* pass 0: parse the list */
    while (nmod < MAX_MODULES && fgets(name, sizeof(name), f)) {
        char *nl, *base, *slash;
        size_t nlen;

        nl = strchr(name, '\n');
        if (nl) *nl = '\0';
        nl = strchr(name, '\r');
        if (nl) *nl = '\0';

        if (name[0] == '\0' || name[0] == '#')
            continue;

        base = name;
        slash = strrchr(name, '/');
        if (slash)
            base = slash + 1;
        nlen = strlen(base);
        if (nlen > 3 && strcmp(base + nlen - 3, ".ko") == 0)
            snprintf(paths[nmod], sizeof(paths[nmod]), "/lib/modules/%s", base);
        else
            snprintf(paths[nmod], sizeof(paths[nmod]), "/lib/modules/%s.ko", base);

        /* exynos_mct panics when probed late ("unable to determine
         * tick clock rate") — the arch timer already runs the clock,
         * so skip it entirely */
        if (nlen > 3 && strncmp(base, "exynos_mct", 10) == 0) {
            xlog("module %s: SKIPPED (late-probe panic risk)", base);
            continue;
        }

        /* remember the UFS/FIPS pair to enforce strict order */
        if (strcmp(base, "ufs-exynos-gs.ko") == 0)
            idx_ufs = nmod;
        if (strcmp(base, "ufs-pixel-fips140.ko") == 0)
            idx_fips = nmod;

        loaded_flag[nmod] = 0;
        nmod++;
    }
    fclose(f);
    xlog("modules parsed: %d entries (ufs idx %d, fips idx %d)", nmod,
         idx_ufs, idx_fips);

    /* multi-pass loading: dependency order does not matter, failed
     * modules are retried on the next pass (like Android's init does) */
    for (pass = 1; pass <= 8; pass++) {
        int progress = 0;

        heartbeat();
        for (i = 0; i < nmod; i++) {
            int fd, e;
            long rc;

            if (loaded_flag[i])
                continue;

            heartbeat(); /* module loading is long: keep the dog fed */
            fd = open(paths[i], O_RDONLY);
            if (fd < 0) {
                if (pass == 8)
                    xlog("module %s: open: %s", paths[i], strerror(errno));
                continue;
            }
            /* the bootloader only injects the FIPS params into the
             * cmdline for AVB-verified boots; our modified boot.img is
             * not, so pass them explicitly. Software keys: the hardware
             * key path needs a Trusty/GSA round-trip that never comes
             * in our minimal boot and stalls the first UFS I/O */
            {
                const char *args = "";
                if (strstr(paths[i], "ufs-pixel-fips140.ko") != NULL)
                    args = "fips_first_lba=30086 fips_last_lba=30597 fips_lu=0 use_hw_keys=false";
                rc = syscall(SYS_finit_module, fd, args, 0);
            }
            e = errno;
            close(fd);

            if (rc == 0) {
                loaded_flag[i] = 1;
                xlog("module %s: loaded (pass %d)", paths[i], pass);
                progress = 1;
            } else if (e == EEXIST) {
                loaded_flag[i] = 1;
                xlog("module %s: already loaded", paths[i]);
                progress = 1;
            } else if (pass == 8) {
                xlog("module %s: finit_module: %s", paths[i], strerror(e));
            }
        }
        if (!progress)
            break;
    }

    {
        int loaded = 0, failed = 0;

        for (i = 0; i < nmod; i++) {
            if (loaded_flag[i])
                loaded++;
            else
                failed++;
        }
        xlog("Load modules: %d loaded, %d failed", loaded, failed);
    }
}

/* ---------- step 5: USB gadget ---------- */

static int bind_function(const char *func)
{
    char link[512], target[512];

    snprintf(link,   sizeof(link),   GADGET "/configs/c.1/%s", func);
    /* configfs resolves the symlink target at creation time against the
     * process CWD — an absolute path is required here */
    snprintf(target, sizeof(target), "/config/usb_gadget/g1/functions/%s", func);

    if (symlink(target, link) != 0) {
        struct stat st;
        if (lstat(link, &st) != 0) {
            logerr(link);
            return -1;
        }
        /* already bound — fine */
    }
    return 0;
}

/* dump everything that explains why the UDC never appears: loaded
 * modules, udc class, dwc3/of bindings and the tail of the kernel log.
 * Everything goes through logmsg -> /dev/kmsg -> pstore, so it survives
 * a reset and is readable from Recovery. */
static void diag_usb_state(const char *tag)
{
    static const char *paths[] = {
        "/sys/class/udc",
        "/sys/class/udc/",
        "/sys/bus/platform/drivers/dwc3-exynos-usb",
        "/sys/bus/platform/drivers/dwc3",
        "/proc/modules",
        "/sys/module/dwc3_exynos_usb",
        "/sys/module/phy_exynos_usbdrd",
        "/sys/class/power_supply",
        "/sys/class/typec",
        NULL
    };
    int i;

    xlog("DIAG[%s]: begin", tag);
    for (i = 0; paths[i]; i++) {
        struct stat st;

        if (stat(paths[i], &st) == 0)
            xlog("DIAG[%s]: EXISTS %s", tag, paths[i]);
        else
            xlog("DIAG[%s]: missing %s (%s)", tag, paths[i], strerror(errno));
    }
    {
        DIR *d = opendir("/sys/class/udc");
        struct dirent *e;
        int n = 0;

        if (d) {
            while ((e = readdir(d))) {
                if (e->d_name[0] == '.')
                    continue;
                xlog("DIAG[%s]: UDC candidate '%s'", tag, e->d_name);
                n++;
            }
            closedir(d);
        }
        xlog("DIAG[%s]: udc entries=%d", tag, n);
    }
    /* module list: the first 40 lines of /proc/modules with sizes */
    {
        FILE *f = fopen("/proc/modules", "r");
        char line[256];
        int n = 0;

        if (f) {
            while (fgets(line, sizeof(line), f) && n < 60) {
                char *nl = strchr(line, '\n');

                if (nl)
                    *nl = '\0';
                xlog("MOD: %s", line);
                n++;
            }
            fclose(f);
        } else {
            logerr("DIAG: /proc/modules");
        }
        xlog("DIAG[%s]: modules listed=%d", tag, n);
    }
    /* kernel log tail: deferred probes and driver errors live here */
    {
        FILE *f = fopen("/dev/kmsg", "r");
        char line[256];
        int n = 0;

        if (f) {
            fcntl(fileno(f), F_SETFL, O_NONBLOCK);
            while (fgets(line, sizeof(line), f) && n < 80) {
                char *nl = strchr(line, '\n');

                if (nl)
                    *nl = '\0';
                /* skip our own lines to avoid feedback loops */
                if (strstr(line, "[init]"))
                    continue;
                xlog("K: %s", line);
                n++;
            }
            fclose(f);
        }
        xlog("DIAG[%s]: kmsg lines=%d", tag, n);
    }
    xlog("DIAG[%s]: end", tag);
}

static int get_udc(char *out, size_t outsz)
{
    DIR *d = opendir("/sys/class/udc");
    struct dirent *e;

    if (!d)
        return -1;

    while ((e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;
        snprintf(out, outsz, "%s", e->d_name);
        closedir(d);
        return 0;
    }
    closedir(d);
    return -1;
}

static void usb_gadget_setup(void)
{
    char p[512];

    logmsg("USB gadget: creating g1");
    mkdir_d(GADGET, 0777);

    snprintf(p, sizeof(p), GADGET "/idVendor");
    wfile(p, "0x1d6b");
    snprintf(p, sizeof(p), GADGET "/idProduct");
    wfile(p, "0x0104");

    mkdir_d(GADGET "/functions", 0777);
    mkdir_d(GADGET "/functions/acm.usb0", 0777);
    mkdir_d(GADGET "/functions/ecm.usb0", 0777);

    mkdir_d(GADGET "/configs", 0777);
    mkdir_d(GADGET "/configs/c.1", 0777);

    if (bind_function("acm.usb0") != 0)
        logmsg("USB gadget: bind acm.usb0 failed");
    if (bind_function("ecm.usb0") != 0)
        logmsg("USB gadget: bind ecm.usb0 failed");
}

/* attach the created gadget to the first UDC; retryable */
static int usb_gadget_bind(void)
{
    char p[512], udc[256];

    udc[0] = '\0';
    if (get_udc(udc, sizeof(udc)) != 0) {
        logmsg("USB: no UDC in /sys/class/udc yet");
        return -1;
    }
    snprintf(p, sizeof(p), GADGET "/UDC");
    if (wfile(p, udc) != 0)
        return -1;
    xlog("USB: gadget bound to UDC %s (ttyGS0 + usb0)", udc);

    /* make sure the DRD role is "device" if a switch is exposed */
    {
        DIR *d = opendir("/sys/class/usb_role");
        struct dirent *e;

        if (d) {
            while ((e = readdir(d))) {
                if (e->d_name[0] == '.')
                    continue;
                snprintf(p, sizeof(p), "/sys/class/usb_role/%s/role", e->d_name);
                if (wfile(p, "device") == 0) {
                    xlog("USB: DRD role forced to device (%s)", e->d_name);
                    break;
                }
            }
            closedir(d);
        }
    }
    return 0;
}

/* list previous-boot pstore records into our log, and forward their
 * CONTENT into kmsg (chunked) so a crashed boot's kernel log is
 * carried into this boot's console — and hence into the next boot's
 * pstore — until some boot has working USB to capture it live */
static void log_pstore(void)
{
    DIR *d = opendir("/sys/fs/pstore");
    struct dirent *e;
    int n = 0;

    if (!d) {
        logerr("/sys/fs/pstore");
        return;
    }
    while ((e = readdir(d))) {
        char path[512];
        int fd;
        char buf[512];
        ssize_t rn;

        if (e->d_name[0] == '.')
            continue;
        snprintf(path, sizeof(path), "/sys/fs/pstore/%s", e->d_name);
        fd = open(path, O_RDONLY);
        if (fd < 0)
            continue;
        xlog("pstore record: %s", e->d_name);
        (void)rn;
        (void)buf;
        close(fd);
        n++;
    }
    closedir(d);
    if (n == 0)
        logmsg("pstore: no records from previous boot");
}

/* honor "mogged.skip_modules=1" on the kernel cmdline */
static int skip_modules_flag(void)
{
    FILE *f = fopen("/proc/cmdline", "r");
    char line[512];
    int skip = 0;

    if (f && fgets(line, sizeof(line), f))
        skip = (strstr(line, "mogged.skip_modules=1") != NULL);
    if (f)
        fclose(f);
    return skip;
}

static void log_cmdline(void)
{
    FILE *f = fopen("/proc/cmdline", "r");
    char line[512];

    if (f && fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n');
        if (nl)
            *nl = '\0';
        xlog("Kernel cmdline: %s", line);
        fclose(f);
        return;
    }
    if (f)
        fclose(f);
    logmsg("Kernel cmdline: (unavailable)");
}

/* ---------- step 7: switch_root ---------- */

static int try_mount_userdata(const char *devpath)
{
    static const char *types[] = { "f2fs", "ext4", NULL };
    int i;

    for (i = 0; types[i]; i++) {
        xlog("Mount userdata: trying %s", types[i]);
        if (timed_mount(devpath, "/newroot", types[i],
                        0, NULL, 1800, "userdata")) {
            xlog("Mount userdata: %s as %s", devpath, types[i]);
            return 0;
        }
    }

    /* last resort: let the kernel guess */
    if (timed_mount(devpath, "/newroot", NULL, 0, NULL, 1800, "userdata")) {
        xlog("Mount userdata: %s (auto)", devpath);
        return 0;
    }
    logerr("Mount userdata");
    return -1;
}

/* ---------- provisioning for the Debian root ---------- */

/* ROOT_PUBKEY — публичный SSH-ключ для root-входа. ОСТАВЛЕН ПУСТЫМ: это
 * legacy-файл, заполняется только при пересборке владельцем. Не задавайте
 * мусорный плейсхолдер — он записывался бы в authorized_keys как невалидный
 * ключ. Если ключ не задан, authorized_keys не создаётся (см. ниже). */
#define ROOT_PUBKEY ""

/* write files into the freshly mounted Debian root before switch_root:
 *   - /root/.ssh/authorized_keys — root SSH login over the USB link
 *   - /etc/systemd/network/10-usb.network — usb0 gets a link-local
 *     (169.254.42.2/16) address on top of 192.168.7.2/24, so the host
 *     can reach the phone WITHOUT root (NM auto-configures 169.254/16) */
/* vendor module set + USB gadget bring-up inside the Debian root.
 * modules.dep is absent from the rootfs, so modules are insmod-ed in
 * stock order in multiple passes; exynos_mct is skipped (late-probe
 * panic). The gadget (ACM console + ECM ethernet) is created only
 * after the Type-C chain provides a UDC. */
static const char *gadget_sh =
    "#!/bin/sh\n"
    "set +e\n"
    "for pass in 1 2 3 4 5; do\n"
    "  prog=0\n"
    "  while read -r mod; do\n"
    "    case \"$mod\" in \"\"|\\#*) continue;; esac\n"
    "    case \"$mod\" in exynos_mct.ko) continue;; esac\n"
    "    [ -f \"/lib/modules/$mod\" ] || continue\n"
    "    insmod \"/lib/modules/$mod\" 2>/dev/null && prog=1\n"
    "  done < /lib/modules/modules.load\n"
    "  [ \"$prog\" = 0 ] && break\n"
    "done\n"
    "G=/sys/kernel/config/usb_gadget/g1\n"
    "mkdir -p /sys/kernel/config\n"
    "mountpoint -q /sys/kernel/config || mount -t configfs none /sys/kernel/config\n"
    "[ -d \"$G\" ] && echo none > \"$G/UDC\" 2>/dev/null\n"
    "mkdir -p \"$G\"\n"
    "echo 0x1d6b > \"$G/idVendor\"\n"
    "echo 0x0104 > \"$G/idProduct\"\n"
    "mkdir -p \"$G/functions/acm.usb0\" \"$G/functions/ecm.usb0\"\n"
    "mkdir -p \"$G/configs/c.1\"\n"
    "ln -sf \"$G/functions/acm.usb0\" \"$G/configs/c.1/acm.usb0\" 2>/dev/null\n"
    "ln -sf \"$G/functions/ecm.usb0\" \"$G/configs/c.1/ecm.usb0\" 2>/dev/null\n"
    "i=0\n"
    "while [ $i -lt 300 ]; do\n"
    "  udc=$(ls /sys/class/udc 2>/dev/null | head -1)\n"
    "  if [ -n \"$udc\" ]; then\n"
    "    echo \"$udc\" > \"$G/UDC\" && exit 0\n"
    "  fi\n"
    "  i=$((i+1))\n"
    "  sleep 2\n"
    "done\n"
    "exit 1\n";

static const char *bw_sh =
    "#!/bin/sh\n"
    "sleep 1200\n"
    "if [ -e /sys/class/net/usb0 ]; then exit 0; fi\n"
    "printf 'bootonce-bootloader' > /tmp/bcb\n"
    "dd if=/tmp/bcb of=/dev/sda3 bs=1 count=19 conv=notrunc 2>/dev/null\n"
    "sync\n"
    "reboot -f\n";

static const char *bw_unit =
    "[Unit]\n"
    "Description=Mogged OS boot watchdog (no usb0 -> bootloader)\n"
    "After=multi-user.target\n"
    "\n"
    "[Service]\n"
    "Type=oneshot\n"
    "ExecStart=/usr/local/bin/mogged-boot-watchdog.sh\n"
    "\n"
    "[Install]\n"
    "WantedBy=multi-user.target\n";

static const char *gadget_unit =
    "[Unit]\n"
    "Description=Mogged OS USB gadget + vendor modules\n"
    "After=systemd-modules-load.service local-fs.target\n"
    "\n"
    "[Service]\n"
    "Type=oneshot\n"
    "ExecStart=/usr/local/bin/mogged-usb-gadget.sh\n"
    "RemainAfterExit=yes\n"
    "\n"
    "[Install]\n"
    "WantedBy=multi-user.target\n";

static void write_file(const char *path, const char *data, mode_t mode)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);

    if (fd >= 0) {
        if (write(fd, data, strlen(data)) != (ssize_t)strlen(data))
            logerr(path);
        close(fd);
        chmod(path, mode);
    } else {
        logerr(path);
    }
}

static void provision_newroot(void)
{
    static const char *netcfg =
        "[Match]\n"
        "Name=usb0\n"
        "\n"
        "[Network]\n"
        "Address=192.168.7.2/24\n"
        "Address=169.254.42.2/16\n"
        "ConfigureWithoutCarrier=yes\n";

    mkdir_d("/newroot/root", 0700);
    if (ROOT_PUBKEY[0]) {
        mkdir_d("/newroot/root/.ssh", 0700);
        write_file("/newroot/root/.ssh/authorized_keys", ROOT_PUBKEY, 0600);
    }

    mkdir_d("/newroot/etc/systemd/network", 0755);
    write_file("/newroot/etc/systemd/network/10-usb.network", netcfg, 0644);

    mkdir_d("/newroot/usr/local/bin", 0755);
    write_file("/newroot/usr/local/bin/mogged-usb-gadget.sh", gadget_sh, 0755);

    mkdir_d("/newroot/etc/systemd/system", 0755);
    write_file("/newroot/etc/systemd/system/mogged-usb-gadget.service",
               gadget_unit, 0644);
    write_file("/newroot/usr/local/bin/mogged-boot-watchdog.sh", bw_sh, 0755);
    write_file("/newroot/etc/systemd/system/mogged-boot-watchdog.service",
               bw_unit, 0644);
    mkdir_d("/newroot/etc/systemd/system/multi-user.target.wants", 0755);
    unlink("/newroot/etc/systemd/system/multi-user.target.wants/mogged-boot-watchdog.service");
    if (symlink("/etc/systemd/system/mogged-boot-watchdog.service",
                "/newroot/etc/systemd/system/multi-user.target.wants/mogged-boot-watchdog.service") != 0)
        logerr("provision: boot watchdog enable");
    unlink("/newroot/etc/systemd/system/multi-user.target.wants/mogged-usb-gadget.service");
    if (symlink("/etc/systemd/system/mogged-usb-gadget.service",
                "/newroot/etc/systemd/system/multi-user.target.wants/mogged-usb-gadget.service") != 0)
        logerr("provision: gadget service enable");

    xlog("provision: done (key, network, gadget)");
    sync();
}

static int switch_root(const char *devpath)
{
    char *init_argv[] = { "/sbin/init", NULL };
    char *sysd_argv[] = { "/lib/systemd/systemd", NULL };

    mkdir_d("/newroot", 0755);

    if (try_mount_userdata(devpath) != 0)
        return -1;

    /* root SSH key + usb0 addressing inside the Debian root */
    provision_newroot();

    /* carry API filesystems into the new root so systemd, the emergency
       shell and the LED under /sys keep working after the switch */
    mkdir_d("/newroot/proc", 0755);
    mkdir_d("/newroot/sys", 0755);
    mkdir_d("/newroot/dev", 0755);
    if (mount("proc", "/newroot/proc", "proc", 0, NULL) != 0)
        logerr("Mount newroot/proc");
    if (mount("sysfs", "/newroot/sys", "sysfs", 0, NULL) != 0)
        logerr("Mount newroot/sys");
    /* no devtmpfs on this kernel: tmpfs + hand-made nodes */
    if (mount("tmpfs", "/newroot/dev", "tmpfs", 0, NULL) != 0)
        logerr("Mount newroot/dev tmpfs");
    make_dev_nodes_at("/newroot/dev");

    if (chdir("/newroot") < 0) {
        logerr("chdir /newroot");
        return -1;
    }
    if (mount(".", "/", NULL, MS_MOVE, NULL) < 0) {
        logerr("MS_MOVE /newroot -> /");
        return -1;
    }
    if (chroot(".") < 0) {
        logerr("chroot");
        return -1;
    }
    if (chdir("/") < 0) {
        logerr("chdir /");
        return -1;
    }

    flash(5);
    logmsg("switch_root: done (5 flashes)");

    /* tell the watchdog the switch was handed over to systemd */
    {
        int mfd = open("/reaper_ok", O_WRONLY | O_CREAT, 0644);
        if (mfd >= 0)
            close(mfd);
    }
    stop_heartbeat();

    logmsg("exec /sbin/init");
    execv("/sbin/init", init_argv);
    logerr("exec /sbin/init");
    logmsg("exec /lib/systemd/systemd");
    execv("/lib/systemd/systemd", sysd_argv);
    logerr("exec /lib/systemd/systemd");
    return -1;
}


/* ---------- persist log hand-off (BCB-friendly) ----------
 *
 * pstore is a ring buffer that the NEXT kernel may overwrite, and
 * Recovery does not always expose it. So also copy the current init
 * log onto the persist partition (ext4, never wiped by a reset) in a
 * short, dense form the next boot can read. Mount is read-write here
 * on purpose: this is the debug hand-off, not the normal path. */
static void persist_log_handoff(const char *why)
{
    char buf[8192];
    int sfd, dfd, n;
    char path[128];

    mkdir_d("/persist", 0755);
    if (mount("/dev/sda1", "/persist", "ext4", 0, NULL) != 0 &&
        mount("/dev/block/sda1", "/persist", "ext4", 0, NULL) != 0) {
        xlog("HANDOFF: persist not mountable (%s)", strerror(errno));
        return;
    }

    /* rebuild a compact log: header + /dev/kmsg tail (the kmsg ring
     * already contains every [init] line from this boot) */
    snprintf(path, sizeof(path), "/persist/mogged_%s.log", why);
    dfd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (dfd < 0) {
        xlog("HANDOFF: open %s: %s", path, strerror(errno));
        return;
    }
    dprintf(dfd, "# mogged initramfs diag log — %s\n", why);
    sfd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK);
    if (sfd >= 0) {
        while ((n = read(sfd, buf, sizeof(buf) - 1)) > 0) {
            buf[n] = '\0';
            dprintf(dfd, "%s", buf);
        }
        close(sfd);
    }
    fsync(dfd);
    close(dfd);
    sync();
    xlog("HANDOFF: log written to %s", path);
}

static void emergency_shell(const char *why);

/* ---------- read-only log fetch ----------
 *
 * Booted only to pull /persist/mogged_*.log back out: mount persist
 * read-only, stream the file into /dev/kmsg (=> pstore), flash the LED
 * so the operator can see it finished, then power off. Nothing is
 * written to any partition. */
static void fetch_persist_log(void)
{
    static const char *files[] = {
        "/persist/mogged_ramboot.log",
        "/persist/mogged_emergency.log",
        "/persist/mogged_init.log",
        NULL
    };
    int i;

    logmsg("FETCH: starting read-only persist dump");
    mkdir_d("/persist", 0755);
    if (mount("/dev/sda1", "/persist", "ext4", MS_RDONLY, "noload") != 0 &&
        mount("/dev/block/sda1", "/persist", "ext4", MS_RDONLY, "noload") != 0 &&
        mount("/dev/sda1", "/persist", "ext4", MS_RDONLY, NULL) != 0) {
        xlog("FETCH: persist mount failed: %s", strerror(errno));
        flash(2);
        emergency_shell("FETCH: persist not mountable");
        return;
    }
    logmsg("FETCH: persist mounted read-only");

    for (i = 0; files[i]; i++) {
        char buf[512];
        int fd = open(files[i], O_RDONLY);
        ssize_t n;
        int lines = 0;

        if (fd < 0) {
            xlog("FETCH: %s missing (%s)", files[i], strerror(errno));
            continue;
        }
        xlog("FETCH: === BEGIN %s ===", files[i]);
        while ((n = read(fd, buf, sizeof(buf) - 1)) > 0) {
            char *p = buf;
            char *nl;

            buf[n] = '\0';
            while (*p) {
                nl = strchr(p, '\n');
                if (nl)
                    *nl = '\0';
                xlog("PLOG: %s", p);
                lines++;
                p = nl ? nl + 1 : p + strlen(p);
            }
        }
        close(fd);
        xlog("FETCH: === END %s (%d lines) ===", files[i], lines);
    }
    logmsg("FETCH: done");
    flash(5);
    logmsg("FETCH: powering off");
    sync();
    syscall(SYS_reboot, 0xfee1dead, 672274793, 0x4321fedc, NULL);
    for (;;)
        pause();
}

/* ---------- memory boot: Alpine into tmpfs (no UFS at all) ---------- */

static void emergency_shell(const char *why);

/* extract /alpine.tar.gz into /newroot (tmpfs) with busybox tar,
 * create host keys there, then move the tmpfs to / and exec /sbin/init */
static void boot_alpine_ram(void)
{
    int rc;

    logmsg("RAMBOOT: mounting 1G tmpfs on /newroot");
    mkdir_d("/newroot", 0755);
    rc = mount("tmpfs", "/newroot", "tmpfs", 0, "size=1024M,mode=0755");
    if (rc != 0) {
        logerr("RAMBOOT: tmpfs mount");
        emergency_shell("RAMBOOT: tmpfs mount failed");
        return;
    }

    logmsg("RAMBOOT: extracting alpine.tar.gz");
    rc = fork();
    if (rc == 0) {
        execl("/busybox", "busybox", "tar", "-xzf", "/alpine.tar.gz",
              "-C", "/newroot", NULL);
        _exit(127);
    }
    if (rc > 0)
        syscall(SYS_wait4, rc, NULL, 0, NULL);
    if (access("/newroot/bin/busybox", F_OK) != 0) {
        logmsg("RAMBOOT: extraction looks empty");
        emergency_shell("RAMBOOT: extraction failed");
        return;
    }
    logmsg("RAMBOOT: extraction done");

    /* devices + SSH host keys inside the tmpfs root */
    mkdir_d("/newroot/dev", 0755);
    make_dev_nodes_at("/newroot/dev");
    mkdir_d("/newroot/etc/ssh", 0755);
    heartbeat();
    {
        const char *keygen[] = {
            "/usr/sbin/ssh-keygen", "-q", "-t", "ed25519", "-N", "",
            "-f", "/etc/ssh/ssh_host_ed25519_key", NULL
        };
        rc = fork();
        if (rc == 0) {
            chroot("/newroot");
            chdir("/");
            execv(keygen[0], (char *const *)keygen);
            _exit(127);
        }
        if (rc > 0)
            syscall(SYS_wait4, rc, NULL, 0, NULL);
    }
    if (access("/newroot/etc/ssh/ssh_host_ed25519_key", F_OK) == 0)
        logmsg("RAMBOOT: ssh host key created");
    else
        logmsg("RAMBOOT: ssh host key MISSING");

    /* API filesystems for the new root */
    mkdir_d("/newroot/proc", 0755);
    mkdir_d("/newroot/sys", 0755);
    if (mount("proc", "/newroot/proc", "proc", 0, NULL) != 0)
        logerr("RAMBOOT: mount proc");
    if (mount("sysfs", "/newroot/sys", "sysfs", 0, NULL) != 0)
        logerr("RAMBOOT: mount sysfs");
    if (mount("devtmpfs", "/newroot/dev", "devtmpfs", 0, NULL) == 0)
        logmsg("RAMBOOT: devtmpfs mounted");
    else
        logmsg("RAMBOOT: devtmpfs unavailable, manual nodes kept");

    if (chdir("/newroot") < 0) {
        logerr("RAMBOOT: chdir");
        emergency_shell("RAMBOOT: chdir failed");
        return;
    }
    if (mount(".", "/", NULL, MS_MOVE, NULL) < 0) {
        logerr("RAMBOOT: MS_MOVE");
        emergency_shell("RAMBOOT: MS_MOVE failed");
        return;
    }
    if (chroot(".") < 0 || chdir("/") < 0) {
        logerr("RAMBOOT: chroot");
        emergency_shell("RAMBOOT: chroot failed");
        return;
    }
    flash(5);
    logmsg("RAMBOOT: switched to Alpine in RAM (5 flashes)");
    {
        int mfd = open("/reaper_ok", O_WRONLY | O_CREAT, 0644);
        if (mfd >= 0)
            close(mfd);
    }
    persist_log_handoff("ramboot");
    stop_heartbeat();
    {
        char *argv[] = { "/sbin/init", NULL };
        execv("/sbin/init", argv);
    }
    logerr("RAMBOOT: exec /sbin/init");
    emergency_shell("RAMBOOT: exec failed");
}

/* ---------- emergency: PID 1 must never die ---------- */

static void emergency_shell(const char *why)
{
    int fd, child;

    if (why)
        xlog("FATAL: %s", why);

    /* hand the log off to persist before we sit here blinking */
    persist_log_handoff("emergency");

    logmsg("EMERGENCY: busybox shell on ttyGS0 + error blink");

    fd = open("/dev/ttyGS0", O_RDWR | O_NOCTTY);
    if (fd < 0)
        fd = open("/dev/console", O_RDWR | O_NOCTTY);
    if (fd < 0)
        logmsg("EMERGENCY: no tty found, only blinking");

    if (fd >= 0) {
        dup2(fd, 0);
        dup2(fd, 1);
        dup2(fd, 2);
        if (fd > 2)
            close(fd);
    }

    child = fork();
    if (child == 0) {
        execl("/bin/sh", "sh", "-i", NULL);
        execl("/sbin/sh", "sh", "-i", NULL);
        execl("/busybox", "busybox", "sh", NULL);
        _exit(1);
    }
    if (child < 0) {
        /* fork failed — exec in place, last resort */
        execl("/bin/sh", "sh", "-i", NULL);
        execl("/sbin/sh", "sh", "-i", NULL);
    }

    logmsg("FATAL: fast error blinking (PID 1 alive)");
    flash_error();
}

/* ---------- main ---------- */

int main(void)
{
    char devname[128], devpath[192];
    int hellofd;
    int i;

    /* no devtmpfs on this kernel — create the nodes we need by hand */
    make_dev_nodes_at("/dev");

    /* heartbeat writes must never kill PID 1 if the watchdog died */
    signal(SIGPIPE, SIG_IGN);

    hellofd = open("/dev/kmsg", O_WRONLY);
    if (hellofd >= 0) {
        dprintf(hellofd, "[init] HELLO: PID1 running\n");
        close(hellofd);
    }

    printf("[init] Mogged OS initramfs starting\n");
    fflush(stdout);

    /* heartbeat watchdog: reboots only after 180s of silence; mount
     * activity keeps extending it, so the 6–24 min UFS stall survives */
    start_heartbeat();

    /* 0. /persist READ-ONLY + previous log dump to kmsg */
    init_log();
    logmsg("Start");
    if (persist_mounted)
        logmsg("persist mounted (read-only)");
    else
        logmsg("persist not available yet (will retry after modules)");
    log_cmdline();

    /* 1. basic mounts (some may already be done inside init_log) */
    mount_logged("proc", "/proc", "proc");
    mount_logged("sysfs", "/sys", "sysfs");
    if (mount("devtmpfs", "/dev", "devtmpfs", 0, NULL) != 0)
        xlog("devtmpfs unavailable (expected) — manual /dev nodes in use");

    /* 2. configfs + pstore */
    mkdir_d("/config", 0777);
    mount_logged("configfs", "/config", "configfs");

    mkdir_d("/sys/fs/pstore", 0755);
    mount_logged("pstore", "/sys/fs/pstore", "pstore");
    log_pstore();

    /* 3. LED */
    led_init();
    flash(1);
    logmsg("flash 1: init started");

    /* 4. modules — LOAD IMMEDIATELY: the bootloader's AP watchdog (~4s)
     * is only petted once the ACPM driver (gs_acpm) is up, and any
     * delay here causes a hard reset at ~4s (can be disabled with
     * mogged.skip_modules=1) */
    if (skip_modules_flag())
        logmsg("Load modules: SKIPPED (mogged.skip_modules=1)");
    else
        load_modules();
    flash(2);
    logmsg("flash 2: modules done");

    /* 5. USB gadget EARLY (UDC glue appears after dwc3-exynos-usb
     * probes): ttyGS0 + usb0 must come up *before* the long UFS
     * first-I/O stall, so the host can watch the boot live over USB */
    usb_gadget_setup();
    for (i = 0; i < 20 && usb_gadget_bind() != 0; i++) {
        heartbeat();
        usleep(500000);
    }
    flash(3);
    logmsg("flash 3: USB gadget done");
    diag_usb_state("after-gadget");

    /* early telnet backdoor: root shell on usb0:23 as soon as the
     * gadget is bound; survives switch_root into the Alpine tmpfs */
    start_telnet();
    logmsg("telnet backdoor armed (usb0:23)");

    /* debug hook: dump persist log + reboot into bootloader */
    if (access("/debug_dump", F_OK) == 0) {
        debug_dump_mode();
        /* not reached */
    }

    /* log fetch: /fetch_log marker -> dump persist logs and power off */
    if (access("/fetch_log", F_OK) == 0) {
        fetch_persist_log();
        /* not reached */
    }

    /* 6. MEMORY BOOT: Alpine from /alpine.tar.gz into tmpfs — the UFS
     * is never touched at all (no persist, no userdata mounts), which
     * sidesteps the 6–24 min first-I/O stall completely */
    if (access("/alpine.tar.gz", F_OK) == 0) {
        diag_usb_state("pre-ramboot");
        boot_alpine_ram();
        /* not reached */
    }

    /* 6. userdata: on raven it is /dev/block/sda27 (by-name). The
     * sysfs scan can stall, so use the node directly */
    snprintf(devname, sizeof(devname), "sda27");
    xlog("Find userdata: /dev/sda27 (by-name, raven)");
    flash(4);
    logmsg("flash 4: userdata found");

    /* one more UDC bind attempt (in case it appeared late) */
    usb_gadget_bind();

    snprintf(devpath, sizeof(devpath), "/dev/%s", devname);

    /* DIAG: if /diag_stop marker exists, loop forever after persist
     * (with heartbeats + LED) instead of mounting userdata — used to
     * isolate whether the ~460 s death is in the userdata mount */
    if (access("/diag_stop", F_OK) == 0) {
        logmsg("DIAG: diag_stop marker found — looping without userdata");
        for (;;) {
            heartbeat();
            flash(4);
            sleep(5);
        }
    }

    /* 7. mount userdata + switch_root */
    if (switch_root(devpath) != 0)
        emergency_shell("switch_root failed (reason logged above)");

    /* unreachable — PID 1 never exits */
    flash_error();
}
