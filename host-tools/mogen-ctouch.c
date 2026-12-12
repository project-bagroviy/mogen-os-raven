/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mogen-ctouch — настоящие касания в Phosh без CONFIG_VT.
 *
 * ПОЧЕМУ ТАК. Бэкенд wlroots `libinput` требует активную libseat-сессию,
 * а сессия требует VT (`/dev/tty0`). В ядре телефона CONFIG_VT отсутствует
 * (см. PROJECT_STATUS.md, запись 2026-12-09 21:45), поэтому
 * `wlr_session_create` вечно ждёт активации: `backend.c:91`.
 * Проверено: libseat (builtin), seatd и тринадцать вариантов LD_PRELOAD-шима
 * не помогают — enable_seat падает в wlr_signal_emit_safe.
 *
 * ОБХОД. `libinput_path_add_device()` работает БЕЗ libseat и БЕЗ сессии:
 *   libinput_path_create_context(&iface, NULL);
 *   libinput_path_add_device(li, "/dev/input/event2");
 * Проверено на устройстве: события TOUCH_DOWN/MOTION/UP приходят с
 * корректными координатами и слотами мультитача.
 *
 * Дальше — не «курсор-мышь»: касание переводится в движение виртуального
 * указателя в точку и левую кнопку. Для GTK (Phosh) это нажатие.
 * Протокол: zwlr_virtual_pointer_manager_v1 (phoc его объявляет).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <poll.h>
#include <libinput.h>
#include <wayland-client.h>
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"

static const char *TOUCH_DEV = "/dev/input/event2";
static int SCREEN_W = 1080;
static int SCREEN_H = 2340;
static int ROTATE90 = 0;   /* физические -> логические */

static struct wl_display *display;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct zwlr_virtual_pointer_manager_v1 *vptr_mgr;
static struct zwlr_virtual_pointer_v1 *vptr;

static volatile sig_atomic_t running = 1;
static void on_term(int s){ (void)s; running = 0; }

/* ---------- libinput ---------- */
static int li_open(const char *path, int flags, void *u)
{
    (void)u;
    int fd = open(path, flags);
    if (fd < 0) fprintf(stderr, "mogen-ctouch: open %s: %s\n", path, strerror(errno));
    return fd < 0 ? -errno : fd;
}
static void li_close(int fd, void *u) { (void)u; close(fd); }
static const struct libinput_interface li_iface = { li_open, li_close };

/* ---------- wl_pointer: запоминаем последнюю позицию и состояние ---------- */
static void p_enter(void *d, struct wl_pointer *p, uint32_t serial,
                    struct wl_surface *s, wl_fixed_t x, wl_fixed_t y)
{ (void)d;(void)p;(void)serial;(void)s;(void)x;(void)y; }
static void p_leave(void *d, struct wl_pointer *p, uint32_t serial,
                    struct wl_surface *s)
{ (void)d;(void)p;(void)serial;(void)s; }
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y)
{ (void)d;(void)p;(void)t;(void)x;(void)y; }
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t t,
                     uint32_t button, uint32_t state)
{ (void)d;(void)p;(void)serial;(void)t;(void)button;(void)state; }
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v)
{ (void)d;(void)p;(void)t;(void)a;(void)v; }
static void p_frame(void *d, struct wl_pointer *p){(void)d;(void)p;}
static void p_axis_source(void *d, struct wl_pointer *p, uint32_t s){(void)d;(void)p;(void)s;}
static void p_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a){(void)d;(void)p;(void)t;(void)a;}
static void p_axis_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v){(void)d;(void)p;(void)a;(void)v;}
static const struct wl_pointer_listener pointer_listener = {
    .enter = p_enter, .leave = p_leave, .motion = p_motion, .button = p_button,
    .axis = p_axis, .frame = p_frame, .axis_source = p_axis_source,
    .axis_stop = p_axis_stop, .axis_discrete = p_axis_discrete,
};

static void seat_caps(void *d, struct wl_seat *s, uint32_t caps)
{
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer) {
        pointer = wl_seat_get_pointer(s);
        wl_pointer_add_listener(pointer, &pointer_listener, NULL);
        fprintf(stderr, "mogen-ctouch: wl_pointer получен\n");
    }
}
static void seat_name(void *d, struct wl_seat *s, const char *n)
{ (void)d;(void)s;(void)n; }
static const struct wl_seat_listener seat_listener = { seat_caps, seat_name };

static void reg_global(void *d, struct wl_registry *r, uint32_t name,
                       const char *iface, uint32_t ver)
{
    (void)d;
    if (!strcmp(iface, wl_seat_interface.name)) {
        seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 7 ? ver : 7);
        wl_seat_add_listener(seat, &seat_listener, NULL);
    } else if (!strcmp(iface, zwlr_virtual_pointer_manager_v1_interface.name)) {
        vptr_mgr = wl_registry_bind(r, name,
                    &zwlr_virtual_pointer_manager_v1_interface, ver < 2 ? ver : 2);
        vptr = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(vptr_mgr, seat);
        fprintf(stderr, "mogen-ctouch: zwlr_virtual_pointer создан\n");
    }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t name)
{ (void)d;(void)r;(void)name; }
static const struct wl_registry_listener reg_listener = { reg_global, reg_remove };

/* ---------- касание -> указатель ---------- */
static int scale_factor(void)
{
    /* Phosh: логическая ширина = физическая / scale. Узнаём у самого Phosh? 
     * Проще: масштаб задаётся снаружи (MOGEN_SCALE), по умолчанию 2. */
    const char *e = getenv("MOGEN_SCALE");
    int s = e ? atoi(e) : 2;
    return s > 0 ? s : 1;
}

static void to_logical(double tx, double ty, double *lx, double *ly)
{
    /* Физический кадр, который мы подаём на панель (mogen-blit), повёрнут:
     * логическая точка (lx,ly) приходит на панель как
     *   x_panel = ly * sw / PW,  y_panel = lx * sh / PH.
     * Обратно: lx = ty * PW / sh, ly = tx * PH / sw.
     * Здесь tx,ty — уже в координатах дисплея headless (как их видит
     * wlr-screencopy), поэтому обратное отображение не нужно: пробник
     * `lt_test` показал координаты прямо в логической сетке самого phoc. */
    (void)ROTATE90;
    *lx = tx;
    *ly = ty;
}

static void emit_motion(double lx, double ly)
{
    if (!vptr) return;
    zwlr_virtual_pointer_v1_motion_absolute(vptr, 0,
        wl_fixed_from_double(lx), wl_fixed_from_double(ly),
        (uint32_t)SCREEN_W, (uint32_t)SCREEN_H);
    zwlr_virtual_pointer_v1_frame(vptr);
    wl_display_flush(display);
}
static void emit_button(int pressed)
{
    if (!vptr) return;
    zwlr_virtual_pointer_v1_button(vptr, 0, 0x110 /*BTN_LEFT*/,
        pressed ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(vptr);
    wl_display_flush(display);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d") && i + 1 < argc) TOUCH_DEV = argv[++i];
        else if (!strcmp(argv[i], "-w") && i + 1 < argc) SCREEN_W = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-h") && i + 1 < argc) SCREEN_H = atoi(argv[++i]);
    }
    const char *e;
    if ((e = getenv("MOGEN_LOG_W"))) SCREEN_W = atoi(e);
    if ((e = getenv("MOGEN_LOG_H"))) SCREEN_H = atoi(e);

    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);

    display = wl_display_connect(NULL);
    if (!display) { fprintf(stderr, "mogen-ctouch: нет Wayland (%s)\n", strerror(errno)); return 1; }
    struct wl_registry *reg = wl_display_get_registry(display);
    wl_registry_add_listener(reg, &reg_listener, NULL);
    wl_display_roundtrip(display);
    wl_display_roundtrip(display);
    if (!vptr_mgr) { fprintf(stderr, "mogen-ctouch: композитор без zwlr_virtual_pointer_manager_v1\n"); return 1; }
    if (!vptr)    { fprintf(stderr, "mogen-ctouch: виртуальный указатель не создан\n"); return 1; }

    struct libinput *li = libinput_path_create_context(&li_iface, NULL);
    if (!li) { fprintf(stderr, "mogen-ctouch: libinput ctx\n"); return 1; }
    struct libinput_device *dev = libinput_path_add_device(li, TOUCH_DEV);
    if (!dev) { fprintf(stderr, "mogen-ctouch: нет %s\n", TOUCH_DEV); return 1; }
    int fd = libinput_get_fd(li);
    fprintf(stderr, "mogen-ctouch: готов, %s -> %dx%d (scale %d)\n",
            TOUCH_DEV, SCREEN_W, SCREEN_H, scale_factor());

    unsigned long frames = 0;
    while (running) {
        struct pollfd pfds[2] = {
            { fd, POLLIN, 0 },
            { wl_display_get_fd(display), POLLIN, 0 },
        };
        if (poll(pfds, 2, 1000) < 0) { if (errno == EINTR) continue; break; }

        /* Wayland */
        if (pfds[1].revents & POLLIN) wl_display_dispatch(display);
        else wl_display_dispatch_pending(display);
        if (wl_display_flush(display) < 0 && errno != EAGAIN) break;

        /* libinput */
        if (pfds[0].revents & POLLIN) {
            if (libinput_dispatch(li) < 0) break;
            struct libinput_event *ev;
            while ((ev = libinput_get_event(li))) {
                enum libinput_event_type t = libinput_event_get_type(ev);
                if (t == LIBINPUT_EVENT_TOUCH_DOWN ||
                    t == LIBINPUT_EVENT_TOUCH_MOTION)
                {
                    struct libinput_event_touch *te = libinput_event_get_touch_event(ev);
                    if (libinput_event_touch_get_slot(te) == 0) {
                        double tx = libinput_event_touch_get_x_transformed(te, SCREEN_W);
                        double ty = libinput_event_touch_get_y_transformed(te, SCREEN_H);
                        double lx, ly; to_logical(tx, ty, &lx, &ly);
                        emit_motion(lx, ly);
                        if (t == LIBINPUT_EVENT_TOUCH_DOWN) {
                            emit_button(1);
                            frames++;
                            if ((frames % 25) == 0)
                                fprintf(stderr, "mogen-ctouch: %lu нажатий\n", frames);
                        }
                    }
                } else if (t == LIBINPUT_EVENT_TOUCH_UP) {
                    struct libinput_event_touch *te = libinput_event_get_touch_event(ev);
                    if (libinput_event_touch_get_slot(te) == 0) emit_button(0);
                }
                libinput_event_destroy(ev);
            }
        }
    }
    if (pointer) wl_pointer_destroy(pointer);
    if (vptr) zwlr_virtual_pointer_v1_destroy(vptr);
    wl_display_disconnect(display);
    return 0;
}
