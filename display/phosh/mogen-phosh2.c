/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mogen-phosh — выводит кадры Phosh (headless-композитор) на панель телефона.
   Phoc без VT работает headless, grim забирает кадр, мы кладём его в DRM. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <wayland-client.h>
#include <sys/mman.h>
#include "wlr-screencopy-unstable-v1-client-protocol.h"

#define B 0x64
struct res_t { uint64_t fb,crtc,conn,enc; uint32_t nfb,ncrtc,nconn,nenc,minw,maxw,minh,maxh; };
struct conn_t { uint64_t encptr,modesptr,propsptr,propvalptr; uint32_t nmodes,nprops,nenc;
                uint32_t encid,connid,conntype,conntypeid,connection,mmw,mmh,subpixel,pad; };
struct mode_t { uint32_t clock; uint16_t hd,hs,he,ht,hsk; uint16_t vd,vs,ve,vt,vsc;
                uint32_t vrefresh,flags,type; char name[32]; };
struct create_dumb { uint32_t height,width,bpp,flags,handle,pitch; uint64_t size; };
struct map_dumb { uint32_t handle,pad; uint64_t offset; };
struct fb_cmd { uint32_t fb_id,width,height,pitch,bpp,depth; uint32_t handle; uint32_t pad[5]; };
struct crtc_cmd { uint64_t connectors_ptr; uint32_t count_connectors;
                  uint32_t crtc_id,fb_id,x,y,gamma_size,mode_valid; struct mode_t mode; };
/* стандартные структуры ядра: сначала указатели, потом id */
struct prop_t { uint64_t values_ptr, enum_blob_ptr; uint32_t prop_id, flags;
                char name[32]; uint32_t count_values, count_enum_blobs; };
struct setprop { uint64_t value; uint32_t prop_id, obj_id; };
#define GETPROPERTY _IOWR(B,0xAA,struct prop_t)
#define SETPROPERTY _IOWR(B,0xAB,struct setprop)
#define GETRES  _IOWR(B,0xA0,struct res_t)
#define GETCONN _IOWR(B,0xA7,struct conn_t)
#define CREATE_DUMB _IOWR(B,0xB2,struct create_dumb)
#define MAP_DUMB    _IOWR(B,0xB3,struct map_dumb)
#define ADDFB  _IOWR(B,0xAE,struct fb_cmd)
#define SETCRTC _IOWR(B,0xA2,struct crtc_cmd)

static inline uint32_t C(uint32_t r,uint32_t g,uint32_t b){ return (b<<24)|(g<<16)|(r<<8); }

static int fd; static struct mode_t gm; static uint32_t gcrtc,gconn,gfb;
static void *gmap; static struct create_dumb gcd; static uint32_t *px;
static int PW,PH,PITCH;

static int apply_crtc(void){
    struct crtc_cmd cr; memset(&cr,0,sizeof cr);
    cr.connectors_ptr=(uint64_t)(uintptr_t)&gconn; cr.count_connectors=1;
    cr.crtc_id=gcrtc; cr.fb_id=gfb; cr.mode_valid=1; cr.mode=gm;
    return ioctl(fd,SETCRTC,&cr);
}

static int drm_init(void){
    fd=open("/dev/dri/card0",O_RDWR);
    if(fd<0){fprintf(stderr,"open card0: %s\n",strerror(errno));return -1;}
    struct res_t r; memset(&r,0,sizeof r); ioctl(fd,GETRES,&r);
    uint32_t *fbs=calloc(r.nfb?r.nfb:1,4),*crtcs=calloc(r.ncrtc?r.ncrtc:1,4),
             *conns=calloc(r.nconn?r.nconn:1,4),*encs=calloc(r.nenc?r.nenc:1,4);
    r.fb=(uint64_t)(uintptr_t)fbs;r.crtc=(uint64_t)(uintptr_t)crtcs;
    r.conn=(uint64_t)(uintptr_t)conns;r.enc=(uint64_t)(uintptr_t)encs;
    ioctl(fd,GETRES,&r);
    gcrtc=crtcs[0]; gconn=conns[0];
    struct conn_t c; memset(&c,0,sizeof c); c.connid=gconn; ioctl(fd,GETCONN,&c);
    struct mode_t *m=calloc(c.nmodes?c.nmodes:1,sizeof *m);
    uint32_t *e=calloc(c.nenc?c.nenc:1,4),*pp=calloc(c.nprops?c.nprops:1,4);
    uint64_t *pv=calloc(c.nprops?c.nprops:1,8);
    c.modesptr=(uint64_t)(uintptr_t)m;c.encptr=(uint64_t)(uintptr_t)e;
    if(c.nprops){c.propsptr=(uint64_t)(uintptr_t)pp;c.propvalptr=(uint64_t)(uintptr_t)pv;}
    ioctl(fd,GETCONN,&c);
    int idx=0;for(uint32_t i=0;i<c.nmodes;i++)if(m[i].hd==1440&&m[i].vd==3120){idx=i;break;}
    gm=m[idx];
    memset(&gcd,0,sizeof gcd); gcd.width=gm.hd;gcd.height=gm.vd;gcd.bpp=32;
    if(ioctl(fd,CREATE_DUMB,&gcd)<0){fprintf(stderr,"dumb: %s\n",strerror(errno));return -1;}
    struct map_dumb mp; memset(&mp,0,sizeof mp); mp.handle=gcd.handle;
    if(ioctl(fd,MAP_DUMB,&mp)<0){fprintf(stderr,"map: %s\n",strerror(errno));return -1;}
    gmap=mmap(NULL,gcd.size,PROT_READ|PROT_WRITE,MAP_SHARED,fd,mp.offset);
    if(gmap==MAP_FAILED){fprintf(stderr,"mmap: %s\n",strerror(errno));return -1;}
    px=(uint32_t*)gmap; PW=gcd.width;PH=gcd.height;PITCH=gcd.pitch/4;
    struct fb_cmd fb; memset(&fb,0,sizeof fb);
    fb.width=gcd.width;fb.height=gcd.height;fb.pitch=gcd.pitch;
    fb.bpp=32;fb.depth=24;fb.handle=gcd.handle;
    ioctl(fd,ADDFB,&fb); gfb=fb.fb_id;
    if(apply_crtc()<0) return -1;
    return 0;
}

/* панель гасится (DPMS Off) — поднимаем её через свойства коннектора */
static uint32_t g_dpms_prop=0;
static int dpms_on(void){
    if(g_dpms_prop){
        struct setprop sp; memset(&sp,0,sizeof sp);
        sp.obj_id=gconn; sp.prop_id=g_dpms_prop; sp.value=0;   /* 0 = On */
        return ioctl(fd,SETPROPERTY,&sp);
    }
    struct conn_t c; memset(&c,0,sizeof c); c.connid=gconn;
    uint32_t *pp=calloc(64,4); uint64_t *pv=calloc(64,8);
    c.nprops=0; c.propsptr=0; c.propvalptr=0;
    c.nmodes=0; c.modesptr=0; c.nenc=0; c.encptr=0;
    if(ioctl(fd,GETCONN,&c)<0){ free(pp); free(pv); return -1; }
    /* второй вызов: отдаём только массив свойств, режимы и энкодеры не просим */
    c.nmodes=0; c.modesptr=0; c.nenc=0; c.encptr=0;
    c.nprops=64; c.propsptr=(uint64_t)(uintptr_t)pp; c.propvalptr=(uint64_t)(uintptr_t)pv;
    if(ioctl(fd,GETCONN,&c)<0){ free(pp); free(pv); return -1; }
    int rc=-1;
    for(uint32_t i=0;i<c.nprops && i<64;i++){
        struct prop_t pr; memset(&pr,0,sizeof pr); pr.prop_id=pp[i];
        if(ioctl(fd,GETPROPERTY,&pr)<0) continue;
        if(!strcmp(pr.name,"DPMS")){
            g_dpms_prop=pp[i];
            struct setprop sp; memset(&sp,0,sizeof sp);
            sp.obj_id=gconn; sp.prop_id=pp[i]; sp.value=0;
            rc=ioctl(fd,SETPROPERTY,&sp);
            fprintf(stderr,"DPMS: свойство найдено, включаю (rc=%d)\n",rc);
            break;
        }
    }
    free(pp); free(pv);
    if(!g_dpms_prop) fprintf(stderr,"DPMS: свойство не найдено\n");
    return rc;
}


/* ─── захват кадра напрямую через wlr-screencopy ─── */
static struct wl_shm *shm;
static struct wl_output *output;
static struct zwlr_screencopy_manager_v1 *scm;
static struct wl_buffer *wbuf;
static uint8_t *wmapped;
static int wstride, wwidth, wheight, wformat;
static volatile int ready, failed;
static volatile int buf_released=1;
static void on_buf_release(void*d,struct wl_buffer*b){(void)d;(void)b; buf_released=1;}
static const struct wl_buffer_listener buf_listener={on_buf_release};

static void sc_buffer(void *d, struct zwlr_screencopy_frame_v1 *f, uint32_t format,
                      uint32_t width, uint32_t height, uint32_t stride){
    (void)d;(void)f;
    wformat=format; wwidth=width; wheight=height; wstride=stride;
}
static void sc_flags(void*d,struct zwlr_screencopy_frame_v1*f,uint32_t fl){(void)d;(void)f;(void)fl;}
static void sc_ready(void *d, struct zwlr_screencopy_frame_v1 *f, uint32_t tv_sec_hi,
                     uint32_t tv_sec_lo, uint32_t tv_nsec){
    (void)d;(void)f;(void)tv_sec_hi;(void)tv_sec_lo;(void)tv_nsec; ready=1;
}
static void sc_failed(void *d, struct zwlr_screencopy_frame_v1 *f){
    (void)d;(void)f; failed=1;
}
static const struct zwlr_screencopy_frame_v1_listener sc_listener={
    sc_buffer, sc_flags, sc_ready, sc_failed
};

static void out_geom(void*d,struct wl_output*o,int32_t x,int32_t y,int32_t pw,int32_t ph,
                     int32_t sub,const char*mk,const char*md,int32_t tr){(void)d;(void)o;(void)x;(void)y;(void)pw;(void)ph;(void)sub;(void)mk;(void)md;(void)tr;}
static void out_mode(void*d,struct wl_output*o,uint32_t fl,int32_t w,int32_t h,int32_t r){(void)d;(void)o;(void)fl;(void)w;(void)h;(void)r;}
static void out_done(void*d,struct wl_output*o){(void)d;(void)o;}
static void out_scale(void*d,struct wl_output*o,int32_t f){(void)d;(void)o;(void)f;}
static void out_name(void*d,struct wl_output*o,const char*n){(void)d;(void)o;(void)n;}
static void out_desc(void*d,struct wl_output*o,const char*n){(void)d;(void)o;(void)n;}
static const struct wl_output_listener out_listener={out_geom,out_mode,out_done,out_scale,out_name,out_desc};

static struct wl_display *dpy;
static int have_output=0;

static void reg_global(void*d,struct wl_registry*r,uint32_t name,const char*iface,uint32_t ver){
    (void)d;
    if(!strcmp(iface,"wl_shm")) shm=wl_registry_bind(r,name,&wl_shm_interface,1);
    else if(!strcmp(iface,"zwlr_screencopy_manager_v1"))
        scm=wl_registry_bind(r,name,&zwlr_screencopy_manager_v1_interface,1);
    else if(!strcmp(iface,"wl_output") && !have_output){
        output=wl_registry_bind(r,name,&wl_output_interface,ver<2?ver:2);
        wl_output_add_listener(output,&out_listener,NULL);
        have_output=1;
    }
}
static void reg_remove(void*d,struct wl_registry*r,uint32_t n){(void)d;(void)r;(void)n;}
static const struct wl_registry_listener reg_listener={reg_global,reg_remove};

static int make_buffer(void){
    if(!shm||!wwidth||!wheight||!wstride) return -1;
    size_t size=(size_t)wstride*wheight;
    int fd=memfd_create("sc",MFD_CLOEXEC);
    if(fd<0) return -1;
    if(ftruncate(fd,(off_t)size)<0){ close(fd); return -1; }
    wmapped=mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(wmapped==MAP_FAILED){ close(fd); return -1; }
    struct wl_shm_pool *pool=wl_shm_create_pool(shm,fd,(int32_t)size);
    wbuf=wl_shm_pool_create_buffer(pool,0,wwidth,wheight,wstride,
                                   wformat==0?WL_SHM_FORMAT_ARGB8888:(enum wl_shm_format)wformat);
    wl_buffer_add_listener(wbuf,&buf_listener,NULL);
    buf_released=1;
    wl_shm_pool_destroy(pool);
    close(fd);
    return 0;
}

/* кадр → панель (поворот 90° влево) */
static void upload(void){
    for(int lx=0; lx<PH; lx++){
        uint32_t *d = px + (size_t)lx*PITCH;
        const uint8_t *row = wmapped + (size_t)lx*wstride;   /* y = lx */
        for(int ly=0; ly<PW; ly++){
            int sx = PW-1-ly;
            const uint8_t *s = row + sx*4;
            d[PW-1-ly] = (s[0]<<24)|(s[1]<<16)|(s[2]<<8);
        }
    }
}

static volatile sig_atomic_t stop=0;
static void on_term(int s){ (void)s; stop=1; }

int main(int argc,char**argv){
    (void)argc;(void)argv;
    const char *fill=getenv("MOGEN_FILL");
    if(drm_init()<0) return 1;
    if(!getenv("MOGEN_NODPMS")){ dpms_on(); usleep(120000); apply_crtc(); }
    signal(SIGTERM,on_term); signal(SIGINT,on_term);
    printf("phosh→DRM: %dx%d (screencopy)\n",PW,PH); fflush(stdout);

    if(fill){
        unsigned r=0,g=0,b=0; sscanf(fill,"%2x%2x%2x",&r,&g,&b);
        for(int y=0;y<PH;y++){uint32_t*d=px+(size_t)y*PITCH;for(int x=0;x<PW;x++)d[x]=C(r,g,b);}
        printf("тест: залито %02x%02x%02x\n",r,g,b); fflush(stdout);
        while(!stop){ dpms_on(); sleep(1);}
        return 0;
    }

    dpy=wl_display_connect(NULL);
    if(!dpy){ fprintf(stderr,"нет соединения с композитором\n"); return 2; }
    struct wl_registry *reg=wl_display_get_registry(dpy);
    wl_registry_add_listener(reg,&reg_listener,NULL);
    wl_display_roundtrip(dpy);
    if(!shm||!scm||!output){ fprintf(stderr,"нет screencopy/shm/output\n"); return 2; }

    int n=0; struct timespec t0,t1; clock_gettime(CLOCK_MONOTONIC,&t0);
    int buf_ok=0;
    while(!stop){
        ready=failed=0;
        /* ждём, пока композитор отпустит прошлый буфер */
        for(int w=0; w<200 && !buf_released && !stop; w++){
            wl_display_dispatch_pending(dpy);
            if(buf_released) break;
            usleep(2000);
            if(wl_display_dispatch(dpy)<0) break;
        }
        buf_released=0;
        struct zwlr_screencopy_frame_v1 *fr=
            zwlr_screencopy_manager_v1_capture_output(scm,0,output);
        zwlr_screencopy_frame_v1_add_listener(fr,&sc_listener,NULL);
        /* ждём buffer-событие, создаём буфер, ждём ready */
        while(!ready && !failed && !stop){
            if(wl_display_dispatch(dpy)<0){ failed=1; break; }
            if(!buf_ok && wwidth && wstride){
                if(make_buffer()==0) buf_ok=1;
            }
            if(buf_ok && !ready && !failed){
                zwlr_screencopy_frame_v1_copy(fr,wbuf);
                /* copy отправляем один раз: помечаем */
                buf_ok=2;
            }
        }
        if(ready && wmapped) upload();
        zwlr_screencopy_frame_v1_destroy(fr);
        buf_ok=0;
        if(n%8==0){ if(!getenv("MOGEN_NODPMS")){ dpms_on(); apply_crtc(); } }
        n++;
        clock_gettime(CLOCK_MONOTONIC,&t1);
        double dt=(t1.tv_sec-t0.tv_sec)+(t1.tv_nsec-t0.tv_nsec)/1e9;
        if(dt>=5.0){ printf("кадров: %d (%.1f fps)\n",n,n/dt); fflush(stdout); n=0; t0=t1; }
    }
    return 0;
}
