/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mogen-keys — кнопки телефона как управление:
     VOLUMEUP   яркость +10%
     VOLUMEDOWN яркость -10%
     POWER      погасить/включить экран
   Читает /dev/input/event0 (gpio_keys), каждое нажатие — короткая вибрация. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <stdint.h>

/* ── DRM: включить панель (DPMS On) ── */
#define DB 'd'
struct res2 { uint64_t fb,crtc,conn,enc; uint32_t nfb,ncrtc,nconn,nenc,minw,maxw,minh,maxh; };
struct conn2 { uint64_t encptr,modesptr,propsptr,propvalptr; uint32_t nmodes,nprops,nenc;
               uint32_t encid,connid,conntype,conntypeid,connection,mmw,mmh,subpixel,pad; };
struct prop2 { uint64_t values_ptr, enum_blob_ptr; uint32_t prop_id, flags;
               char name[32]; uint32_t count_values, count_enum_blobs; };
struct setp  { uint64_t value; uint32_t prop_id, obj_id; };
#define DRM_GETRES  _IOWR(DB,0xA0,struct res2)
#define DRM_GETCONN _IOWR(DB,0xA7,struct conn2)
#define DRM_GETPROP _IOWR(DB,0xAA,struct prop2)
#define DRM_SETPROP _IOWR(DB,0xAB,struct setp)

static int drm_dpms_on(void){
    int d=open("/dev/dri/card0",O_RDWR|O_CLOEXEC);
    if(d<0) return -1;
    struct res2 r; memset(&r,0,sizeof r);
    uint32_t *crtcs=calloc(4,4),*conns=calloc(4,4),*encs=calloc(4,4);
    r.crtc=(uint64_t)(uintptr_t)crtcs;
    r.conn=(uint64_t)(uintptr_t)conns; r.enc=(uint64_t)(uintptr_t)encs;
    if(ioctl(d,DRM_GETRES,&r)<0){ close(d); free(crtcs);free(conns);free(encs); return -1; }
    /* r.nfb заполнен реальным числом framebuffer'ов только ПОСЛЕ DRM_GETRES —
       alloc до вызова брал r.nfb==0 → calloc(1,…) и переполнение при >1 FB. */
    uint32_t *fbs=calloc(r.nfb?r.nfb:1,4);
    if(!fbs){ close(d); free(crtcs);free(conns);free(encs); return -1; }
    r.fb=(uint64_t)(uintptr_t)fbs;
    if(ioctl(d,DRM_GETRES,&r)<0){ close(d); free(fbs);free(crtcs);free(conns);free(encs); return -1; }
    uint32_t conn=conns[0];
    struct conn2 c; memset(&c,0,sizeof c); c.connid=conn;
    if(ioctl(d,DRM_GETCONN,&c)<0){ close(d); free(fbs);free(crtcs);free(conns);free(encs); return -1; }
    uint32_t np=c.nprops;
    uint32_t *pp=calloc(np?np:1,4); uint64_t *pv=calloc(np?np:1,8);
    c.nmodes=0; c.modesptr=0; c.nenc=0; c.encptr=0;
    c.nprops=np; c.propsptr=(uint64_t)(uintptr_t)pp; c.propvalptr=(uint64_t)(uintptr_t)pv;
    int rc=-1;
    if(ioctl(d,DRM_GETCONN,&c)==0){
        for(uint32_t i=0;i<c.nprops && i<np;i++){
            struct prop2 pr; memset(&pr,0,sizeof pr); pr.prop_id=pp[i];
            if(ioctl(d,DRM_GETPROP,&pr)<0) continue;
            if(!strcmp(pr.name,"DPMS")){
                struct setp sp; memset(&sp,0,sizeof sp);
                sp.value=0; sp.prop_id=pp[i]; sp.obj_id=conn;
                rc=ioctl(d,DRM_SETPROP,&sp);
                break;
            }
        }
    }
    free(pp);free(pv);free(fbs);free(crtcs);free(conns);free(encs);
    close(d);
    return rc;
}

#define BL   "/sys/class/backlight/panel0-backlight"
#define PCTF "/run/mogen-bright"

static int rd(const char *p){ FILE*f=fopen(p,"r"); if(!f)return -1; int v=-1; if(fscanf(f,"%d",&v)!=1)v=-1; fclose(f); return v; }
static int wr(const char *p,int v){ FILE*f=fopen(p,"w"); if(!f)return -1; fprintf(f,"%d\n",v); fclose(f); return 0; }

static int get_pct(void){
    int p=rd(PCTF);
    if(p>0) return p;
    int b=rd(BL"/brightness"), m=rd(BL"/max_brightness");
    return (b>0&&m>0)? b*100/m : 10;
}
static void set_pct(int p){
    if (p < 1) p = 1;
    if (p > 100) p = 100;
    int m=rd(BL"/max_brightness"); if(m<=0) m=3152;
    int v=m*p/100; if(v<1) v=1;
    wr(BL"/brightness",v); wr(PCTF,p);
    printf("яркость %d%% (%d/%d)\n",p,v,m); fflush(stdout);
}
static void buzz(int ms){
    char c[128]; snprintf(c,sizeof c,"/usr/local/bin/mogen-vib %d 120 >/dev/null 2>&1 &",ms);
    if(system(c)!=0){}
}
/* будим панель: DPMS On через свойство DRM + bl_power=0 */
static void wake_screen(void){
    /* 1) панель из bl_power 2) DPMS On напрямую 3) кадры заново */
    wr(BL"/bl_power", 0);
    drm_dpms_on();
}
/* Blitter держит DRM и блокируется в CREATE_DUMB, когда панель в DPMS Off.
 * Поэтому при гашении его надо останавливать, а при пробуждении — поднимать
 * заново, иначе после кнопки питания экран остаётся чёрным. */
static void stop_blitter(void){
    if(system("pkill -9 -x mogen-blit")!=0){}
}
static void start_blitter(void){
    if(system("setsid env XDG_RUNTIME_DIR=/run/user/0 WAYLAND_DISPLAY=wayland-0 "
               "MOGEN_MODE=1080x2340 /usr/local/bin/mogen-blit "
               ">>/var/log/mogen-blit.log 2>&1 &")!=0){}
}
static void toggle_screen(void){
    int p=rd(BL"/bl_power");
    if(p>0){                       /* экран погашен → будим */
        wake_screen();
        start_blitter();
        if(system("/usr/local/bin/mogen-wake >/dev/null 2>&1 &")!=0){}
        printf("экран: пробуждён\n"); fflush(stdout);
    } else {                       /* экран горит → гасим */
        stop_blitter();
        wr(BL"/bl_power", 1);
        printf("экран: погашен\n"); fflush(stdout);
    }
}

int main(void){
    int fd=open("/dev/input/event0",O_RDONLY);
    if(fd<0){ perror("event0"); return 1; }
    /* начальный процент берём из sysfs */
    if(rd(PCTF)<=0) wr(PCTF,get_pct());
    printf("кнопки: power=экран, vol+=ярче, vol-=темнее (старт %d%%)\n",get_pct()); fflush(stdout);
    struct input_event ev;
    for(;;){
        ssize_t n=read(fd,&ev,sizeof ev);
        if(n!=(ssize_t)sizeof ev) { if(n<0) usleep(200000); continue; }
        if(ev.type!=EV_KEY || ev.value!=1) continue;   /* только нажатие */
        switch(ev.code){
            case KEY_VOLUMEUP:   buzz(20); set_pct(get_pct()+10); break;
            case KEY_VOLUMEDOWN: buzz(20); set_pct(get_pct()-10); break;
            case KEY_POWER:      buzz(30); toggle_screen(); break;
            default: break;
        }
    }
    return 0;
}
