/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mogen-inject — подаёт тачскрин в Wayland-композитор как виртуальный указатель.
   Нужно потому, что headless-бэкенд wlroots не имеет устройств ввода,
   а Phosh без seat с клавиатурой падает. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <time.h>
#include <linux/input.h>
#include <wayland-client.h>
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"
#include "zwp-virtual-keyboard-unstable-v1-client-protocol.h"

static struct wl_seat *seat;
static struct zwlr_virtual_pointer_manager_v1 *vpm;
static struct zwlr_virtual_pointer_v1 *vp;
static struct zwp_virtual_keyboard_manager_v1 *vkm;
static struct zwp_virtual_keyboard_v1 *vk;

static void seat_caps(void *d, struct wl_seat *s, uint32_t caps){ (void)d;(void)s;(void)caps; }
static const struct wl_seat_listener seat_listener = { seat_caps, NULL };

static void reg_global(void *d, struct wl_registry *r, uint32_t name,
                       const char *iface, uint32_t ver){
    (void)d;(void)ver;
    if(!strcmp(iface,"wl_seat"))
        seat = wl_registry_bind(r,name,&wl_seat_interface,5);
    else if(!strcmp(iface,"zwlr_virtual_pointer_manager_v1"))
        vpm = wl_registry_bind(r,name,&zwlr_virtual_pointer_manager_v1_interface,1);
    else if(!strcmp(iface,"zwp_virtual_keyboard_manager_v1"))
        vkm = wl_registry_bind(r,name,&zwp_virtual_keyboard_manager_v1_interface,1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n){ (void)d;(void)r;(void)n; }
static const struct wl_registry_listener reg_listener = { reg_global, reg_remove };

/* логический размер выхода (после масштаба) и размер тачскрина */
static int logw=360, logh=780, touchw=1440, touchh=3120;
static void load_geom(void){
    const char*e;
    if((e=getenv("MOGEN_LOG_W"))) logw=atoi(e);
    if((e=getenv("MOGEN_LOG_H"))) logh=atoi(e);
    if((e=getenv("MOGEN_TOUCH_W"))) touchw=atoi(e);
    if((e=getenv("MOGEN_TOUCH_H"))) touchh=atoi(e);
}
static int mx(int x){ return x*logw/touchw; }
static int my(int y){ return y*logh/touchh; }

static uint32_t now_ms(void){
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint32_t)(ts.tv_sec*1000 + ts.tv_nsec/1000000);
}

static const char *KEYMAP =
"xkb_keymap { xkb_keycodes { include \"evdev+aliases(qwerty)\" };\n"
"             xkb_types    { include \"complete\" };\n"
"             xkb_compat   { include \"complete\" };\n"
"             xkb_symbols  { include \"pc+us\" };\n"
"             xkb_geometry { include \"pc(pc105)\" }; };\n";

int main(int argc, char **argv){
    load_geom();
    struct wl_display *dpy = wl_display_connect(NULL);
    if(!dpy){ fprintf(stderr,"нет соединения с композитором\n"); return 1; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg,&reg_listener,NULL);
    wl_display_roundtrip(dpy);

    if(!vpm){ fprintf(stderr,"композитор без wlr-virtual-pointer\n"); return 2; }
    vp = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(vpm, seat);

    if(vkm){
        int fd = memfd_create("keymap",0);
        if(fd>=0){ if(write(fd,KEYMAP,strlen(KEYMAP))<0){} lseek(fd,0,SEEK_SET); }
        vk = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(vkm,seat,fd);
        /* сначала keymap, иначе композитор рвёт соединение
           («Cannot send a modifier state before defining a keymap») */
        if(fd>=0){
            zwp_virtual_keyboard_v1_keymap(vk, 1 /* XKB_V1 */, fd, strlen(KEYMAP));
            close(fd);
        }
        zwp_virtual_keyboard_v1_modifiers(vk,0,0,0,0);
    } else fprintf(stderr,"без виртуальной клавиатуры (нет менеджера)\n");
    wl_display_roundtrip(dpy);

    if(argc>3 && !strcmp(argv[1],"--tap")){
        int tx=atoi(argv[2]), ty=atoi(argv[3]);
        zwlr_virtual_pointer_v1_motion_absolute(vp,now_ms(),mx(tx),my(ty),logw,logh);
        zwlr_virtual_pointer_v1_frame(vp); wl_display_flush(dpy);
        usleep(40000);
        zwlr_virtual_pointer_v1_button(vp,now_ms(),BTN_LEFT,1);
        zwlr_virtual_pointer_v1_frame(vp); wl_display_flush(dpy);
        usleep(60000);
        zwlr_virtual_pointer_v1_button(vp,now_ms(),BTN_LEFT,0);
        zwlr_virtual_pointer_v1_frame(vp); wl_display_flush(dpy);
        printf("тап %d %d\n",tx,ty);
        return 0;
    }
    if(argc>1 && !strcmp(argv[1],"--swipe-up")){
        int cx=720;
        zwlr_virtual_pointer_v1_motion_absolute(vp,now_ms(),mx(cx),my(3100),logw,logh);
        zwlr_virtual_pointer_v1_frame(vp);
        zwlr_virtual_pointer_v1_button(vp,now_ms(),BTN_LEFT,1);
        zwlr_virtual_pointer_v1_frame(vp); wl_display_flush(dpy);
        usleep(60000);
        for(int y=3100; y>=350; y-=55){
            zwlr_virtual_pointer_v1_motion_absolute(vp,now_ms(),mx(cx),my(y),logw,logh);
            zwlr_virtual_pointer_v1_frame(vp);
            wl_display_flush(dpy);
            usleep(12000);
        }
        usleep(50000);
        zwlr_virtual_pointer_v1_button(vp,now_ms(),BTN_LEFT,0);
        zwlr_virtual_pointer_v1_frame(vp); wl_display_flush(dpy);
        printf("свайп вверх отправлен\n");
        return 0;
    }
    int tf = open("/dev/input/event2",O_RDONLY);
    if(tf<0){ perror("event2"); return 3; }
    printf("инжектор: тач → Wayland (%dx%d)\n",1440,3120); fflush(stdout);

    struct input_event ev; int x=0,y=0,down=0;
    for(;;){
        ssize_t n=read(tf,&ev,sizeof ev);
        if(n!=(ssize_t)sizeof ev) continue;
        if(ev.type==EV_ABS){
            /* тачскрин шлёт мультитач: ABS_MT_POSITION_X/Y (53/54),
               ABS_X/Y (0/1) при этом могут не приходить вообще */
            if(ev.code==ABS_MT_POSITION_X) x=ev.value;
            else if(ev.code==ABS_MT_POSITION_Y) y=ev.value;
            else if(ev.code==ABS_X) x=ev.value;
            else if(ev.code==ABS_Y) y=ev.value;
            if(down){
                zwlr_virtual_pointer_v1_motion_absolute(vp,now_ms(),mx(x),my(y),logw,logh);
                zwlr_virtual_pointer_v1_frame(vp);
                wl_display_flush(dpy);
            }
        } else if(ev.type==EV_ABS && ev.code==ABS_MT_TRACKING_ID){
            if(ev.value>=0 && !down){          /* палец опущен */
                down=1;
                zwlr_virtual_pointer_v1_motion_absolute(vp,now_ms(),mx(x),my(y),logw,logh);
                zwlr_virtual_pointer_v1_frame(vp);
                zwlr_virtual_pointer_v1_button(vp,now_ms(),BTN_LEFT,1);
                zwlr_virtual_pointer_v1_frame(vp);
                wl_display_flush(dpy);
            } else if(ev.value<0 && down){     /* палец поднят */
                down=0;
                zwlr_virtual_pointer_v1_button(vp,now_ms(),BTN_LEFT,0);
                zwlr_virtual_pointer_v1_frame(vp);
                wl_display_flush(dpy);
            }
        } else if(ev.type==EV_KEY && ev.code==BTN_TOUCH){
            if(ev.value==1){
                down=1;
                zwlr_virtual_pointer_v1_motion_absolute(vp,now_ms(),mx(x),my(y),logw,logh);
                zwlr_virtual_pointer_v1_frame(vp);
                zwlr_virtual_pointer_v1_button(vp,now_ms(),BTN_LEFT,1);
                zwlr_virtual_pointer_v1_frame(vp);
            } else if(down){
                down=0;
                zwlr_virtual_pointer_v1_button(vp,now_ms(),BTN_LEFT,0);
                zwlr_virtual_pointer_v1_frame(vp);
            }
            wl_display_flush(dpy);
        }
    }
    return 0;
}
