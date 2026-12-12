/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
// term.c — интерактивный терминал MOGEN OS на экране телефона
// pty + bash + DRM отображение + приём ввода через FIFO
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <termios.h>
#include <stdint.h>
#include <signal.h>
#include <poll.h>
#include <stdarg.h>
#include <termios.h>
#include <sys/wait.h>
#include <sys/stat.h>

#include "font_data.h"

#define B 'd'
struct res_t { uint64_t fb,crtc,conn,enc; uint32_t nfb,ncrtc,nconn,nenc,minw,maxw,minh,maxh; };
#define GETRES _IOWR(B,0xA0,struct res_t)
struct conn_t { uint64_t encptr,modesptr,propsptr,propvalptr; uint32_t nmodes,nprops,nenc;
                uint32_t encid,connid,conntype,conntypeid,connection,mmw,mmh,subpixel,pad; };
#define GETCONN _IOWR(B,0xA7,struct conn_t)
struct mode_t { uint32_t clock; uint16_t hd,hs,he,ht,hsk; uint16_t vd,vs,ve,vt,vsc;
                uint32_t vrefresh,flags,type; char name[32]; };
struct create_dumb { uint32_t height,width,bpp,flags,handle,pitch; uint64_t size; };
#define CREATE_DUMB _IOWR(B,0xB2,struct create_dumb)
struct map_dumb { uint32_t handle,pad; uint64_t offset; };
#define MAP_DUMB _IOWR(B,0xB3,struct map_dumb)
struct fb_cmd { uint32_t fb_id,width,height,pitch,bpp,depth; uint32_t handle; uint32_t pad[5]; };
#define ADDFB _IOWR(B,0xAE,struct fb_cmd)
struct crtc_cmd { uint64_t connectors_ptr; uint32_t count_connectors;
                  uint32_t crtc_id,fb_id,x,y,gamma_size,mode_valid; struct mode_t mode; };
#define SETCRTC _IOWR(B,0xA2,struct crtc_cmd)

/* панель: байты [A,R,G,B] → значение 0xBBGGRR00 */
static inline uint32_t C(uint32_t rgb){
    uint32_t r=(rgb>>16)&0xFF, g=(rgb>>8)&0xFF, b=rgb&0xFF;
    return (b<<24)|(g<<16)|(r<<8);
}

/* ─── отладка: лог + дамп экрана по SIGUSR1 ─── */
static int g_logfd=-1;
static void dbg(const char*fmt,...){
    if(g_logfd<0) g_logfd=open("/tmp/term_dbg.log",O_WRONLY|O_CREAT|O_APPEND,0644);
    if(g_logfd<0) return;
    char b[600]; va_list ap; va_start(ap,fmt);
    int n=vsnprintf(b,sizeof b,fmt,ap); va_end(ap);
    if(n>0){ if(n>(int)sizeof b-2)n=sizeof b-2; b[n++]='\n'; write(g_logfd,b,n); }
}
static volatile sig_atomic_t g_dump=0;
static void on_usr1(int s){ (void)s; g_dump=1; }

static int fd; static struct mode_t gm; static uint32_t gcrtc,gconn,gfb;
static void *gmap; static struct create_dumb gcd; static uint32_t *px;
static int PW,PH,PITCH,LW,LH;
static int SCALE=3, CW, CH;
static uint32_t COL_BG, COL_FG, COL_GREEN, COL_YELLOW, COL_CYAN, COL_DIM, COL_RED;

static int drm_init(void){
    fd=open("/dev/dri/card0",O_RDWR);
    if(fd<0){fprintf(stderr,"[dbg] open FAIL %d\n",errno);return -1;}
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
    if(ioctl(fd,CREATE_DUMB,&gcd)<0){fprintf(stderr,"[dbg] CREATE_DUMB fail %d\n",errno);return -1;}
    struct map_dumb mp; memset(&mp,0,sizeof mp); mp.handle=gcd.handle;
    if(ioctl(fd,MAP_DUMB,&mp)<0){fprintf(stderr,"[dbg] MAP_DUMB fail %d\n",errno);return -1;}
    gmap=mmap(NULL,gcd.size,PROT_READ|PROT_WRITE,MAP_SHARED,fd,mp.offset);
    if(gmap==MAP_FAILED){fprintf(stderr,"[dbg] mmap fail %d\n",errno);return -1;}
    px=(uint32_t*)gmap; PW=gcd.width;PH=gcd.height;PITCH=gcd.pitch/4;
    LW=PH; LH=PW;
    struct fb_cmd fb; memset(&fb,0,sizeof fb);
    fb.width=gcd.width;fb.height=gcd.height;fb.pitch=gcd.pitch;
    fb.bpp=32;fb.depth=24;fb.handle=gcd.handle;
    ioctl(fd,ADDFB,&fb);
    gfb=fb.fb_id;
    struct crtc_cmd cr; memset(&cr,0,sizeof cr);
    cr.connectors_ptr=(uint64_t)(uintptr_t)&gconn;cr.count_connectors=1;
    cr.crtc_id=gcrtc;cr.fb_id=gfb;cr.mode_valid=1;cr.mode=gm;
    if(ioctl(fd,SETCRTC,&cr)<0){fprintf(stderr,"[dbg] SETCRTC fail %d\n",errno);return -1;}
    return 0;
}
/* ══════ MOGEN CLOCK v2 — ядовито-зелёный, жирные штрихи ══════ */
#include <time.h>

#define BOLD 40                 /* утолщение штрихов, пикселей */
static int SX=77, SY=87;        /* 5*8*77 + 40 = 3120 */
static int OX=38, OY=134;       /* центровка по чернилам цифр (строки 2..11, столбцы 1..6) */
static uint32_t COL_DIG;

static void putlog(int lx,int ly,uint32_t color){
    if(lx<0||lx>=LW||ly<0||ly>=LH) return;
    px[lx*PITCH + (PW-1-ly)] = color;
}
/* жирный глиф: каждый пиксель шрифта заливается блоком (SX+BOLD) x (SY+BOLD) */
static void draw_glyph(int lx,int ly,unsigned char ch,uint32_t color){
    if(ch<32||ch>127) return;
    const unsigned char*g=font8x16[ch-32];
    for(int r=0;r<16;r++){
        unsigned char b=g[r];
        for(int c=0;c<8;c++) if(b&(0x80>>c)){
            int bx=lx+c*SX, by=ly+r*SY;
            for(int sy=0;sy<SY+BOLD;sy++){
                int Y=by+sy;
                if(Y<0||Y>=LH) continue;
                for(int sx=0;sx<SX+BOLD;sx++){
                    int X=bx+sx;
                    if(X<0||X>=LW) continue;
                    px[X*PITCH + (PW-1-Y)] = color;
                }
            }
        }
    }
}
/* дискретный RGB: 60 шагов (6 переходов x 10 градаций на канал), шаг = 1 секунда */
static uint32_t rgb_step(long tt){
    int ph=(int)(tt%60);
    int seg=ph/10, i=ph%10;
    int v=i*255/9;                 /* 10 градаций: 0,28,56,...,255 */
    int rr=0,gg=0,bb=0;            /* не R/G/B: в этом файле B — макрос ioctl */
    switch(seg){
        case 0: rr=255;   gg=v;     bb=0;   break; /* красный  -> жёлтый   */
        case 1: rr=255-v; gg=255;   bb=0;   break; /* жёлтый   -> зелёный  */
        case 2: rr=0;     gg=255;   bb=v;   break; /* зелёный  -> циан     */
        case 3: rr=0;     gg=255-v; bb=255; break; /* циан     -> синий    */
        case 4: rr=v;     gg=0;     bb=255; break; /* синий    -> маджента */
        case 5: rr=255;   gg=0;     bb=255-v; break;/* маджента -> красный */
    }
    return ((uint32_t)rr<<16)|((uint32_t)gg<<8)|(uint32_t)bb;
}
static int read_int(const char *path){
    FILE *f=fopen(path,"r");
    if(!f) return -1;
    int v=-1;
    if(fscanf(f,"%d",&v)!=1) v=-1;
    fclose(f);
    return v;
}
static uint32_t dim_color(uint32_t c,int pct){
    uint32_t rr=((c>>8)&0xFF)*(uint32_t)pct/100;
    uint32_t gg=((c>>16)&0xFF)*(uint32_t)pct/100;
    uint32_t bb=((c>>24)&0xFF)*(uint32_t)pct/100;
    return (bb<<24)|(gg<<16)|(rr<<8);
}
static void draw_small(int x,int y,const char*s,int sx,int sy,int bold,uint32_t col){
    for(int i=0;s[i];i++){
        unsigned char ch=(unsigned char)s[i];
        if(ch<32||ch>127) continue;
        const unsigned char*g=font8x16[ch-32];
        for(int r=0;r<16;r++){
            unsigned char b=g[r];
            for(int c=0;c<8;c++) if(b&(0x80>>c)){
                int bx=x+i*8*sx+c*sx, by=y+r*sy;
                for(int yy=0;yy<sy+bold;yy++) for(int xx=0;xx<sx+bold;xx++){
                    int X=bx+xx, Y=by+yy;
                    if(X>=0&&X<LW&&Y>=0&&Y<LH) px[X*PITCH + (PW-1-Y)] = col;
                }
            }
        }
    }
}
static void dump_frame(const char *fn){
    FILE *f=fopen(fn,"wb");
    if(!f) return;
    int sw=4;
    fprintf(f,"P6\n%d %d\n255\n",LW/sw,LH/sw);
    for(int y=0;y<LH;y+=sw){
        for(int x=0;x<LW;x+=sw){
            uint32_t v=px[x*PITCH + (PW-1-y)];
            unsigned char p[3];
            p[0]=(v>>8)&0xFF; p[1]=(v>>16)&0xFF; p[2]=(v>>24)&0xFF;
            fwrite(p,1,3,f);
        }
    }
    fclose(f);
    dbg("frame dumped %s",fn);
}
static void commit(void){
    struct crtc_cmd cr; memset(&cr,0,sizeof cr);
    cr.connectors_ptr=(uint64_t)(uintptr_t)&gconn; cr.count_connectors=1;
    cr.crtc_id=gcrtc; cr.fb_id=gfb; cr.mode_valid=1; cr.mode=gm;
    ioctl(fd,SETCRTC,&cr);
}
static void clear_screen(void){
    uint32_t n=PITCH*PH;
    for(uint32_t i=0;i<n;i++) px[i]=COL_BG;
}
static void draw_time(int hh,int mm){
    char s[6];
    s[0]='0'+hh/10; s[1]='0'+hh%10; s[2]=':'; s[3]='0'+mm/10; s[4]='0'+mm%10; s[5]=0;
    clear_screen();
    /* центровка по фактическим чернилам кадра: у разных цифр разный bbox */
    int cmin=999,cmax=-1,rmin=999,rmax=-1;
    int cmc=999, cmx=-1;                  /* столбцы двоеточия */
    for(int i=0;i<5;i++){
        const unsigned char*g=font8x16[(unsigned char)s[i]-32];
        for(int r=0;r<16;r++) for(int c=0;c<8;c++) if(g[r]&(0x80>>c)){
            int ac=i*8+c;
            if(ac<cmin) cmin=ac; if(ac>cmax) cmax=ac;
            if(r<rmin) rmin=r;   if(r>rmax) rmax=r;
            if(i==2){ if(ac<cmc) cmc=ac; if(ac>cmx) cmx=ac; }
        }
    }
    if(cmax<0){ cmin=0; cmax=39; rmin=2; rmax=11; }
    int ink_w=(cmax-cmin+1)*SX+BOLD;
    int ink_h=(rmax-rmin+1)*SY+BOLD;
    int ox=(LW-ink_w)/2 - cmin*SX;
    int oy=(LH-ink_h)/2 - rmin*SY;
    for(int i=0;i<5;i++)
        draw_glyph(ox+i*8*SX, oy, (unsigned char)s[i], COL_DIG);   /* двоеточие тоже переливается */

    /* батарея: мелкий жирный процент сверху справа */
    int cap=read_int("/sys/class/power_supply/battery/capacity");
    if(cap>=0){
        char b[12];
        snprintf(b,sizeof b,"%d%%",cap);
        int sx=7, sy=9, bold=3;
        int w=(int)strlen(b)*8*sx+bold, h=16*sy+bold;
        int cap_y = 78;                  /* над цифрами: их чернила начинаются с 265 */
        /* «вровень»: центр индикатора = оптический центр двоеточия */
        float colon_cx = (float)ox + ((float)(cmc+cmx)/2.0f)*(float)SX + (float)(SX+BOLD)/2.0f;
        int cap_x = (int)(colon_cx - (float)w/2.0f + 0.5f);
        draw_small(cap_x, cap_y, b, sx, sy, bold, dim_color(COL_DIG,80));
        (void)h;
    }
    commit();
    dbg("center ox=%d oy=%d ink=%dx%d",ox,oy,ink_w,ink_h);
}

int main(int argc,char**argv){
    setenv("TZ", argc>1?argv[1]:"Europe/Kiev", 1);
    tzset();

    COL_BG=C(0x000000);
    COL_DIG=C(0x00FF41);        /* ядовито-зелёный (matrix/neon) */
    COL_FG=COL_DIG; COL_GREEN=COL_DIG; COL_YELLOW=COL_DIG;
    COL_CYAN=COL_DIG; COL_DIM=COL_DIG; COL_RED=COL_DIG;

    if(drm_init()<0){ fprintf(stderr,"DRM fail\n"); return 1; }
    dbg("clock2 start pid=%d LW=%d LH=%d",(int)getpid(),LW,LH);

    int last_hh=-1, last_mm=-1; uint32_t last_col=0;
    signal(SIGUSR1,on_usr1);
    for(;;){
        if(g_dump){ g_dump=0; dump_frame("/tmp/clock_frame.ppm"); }
        long tt=(long)time(NULL);
        struct tm tm; localtime_r(&(time_t){tt},&tm);
        uint32_t col=rgb_step(tt);
        if(tm.tm_hour!=last_hh || tm.tm_min!=last_mm || col!=last_col){
            last_hh=tm.tm_hour; last_mm=tm.tm_min; last_col=col;
            COL_DIG=C(col);
            draw_time(last_hh,last_mm);
            dbg("draw %02d:%02d col=%06X",last_hh,last_mm,col);
        }
        usleep(200000);
    }
    return 0;
}
