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
#include <png.h>
#include <pngconf.h>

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
    int tw=1440, th=3120;
    const char *ms=getenv("MOGEN_MODE");
    if(ms){ int a=0,b=0; if(sscanf(ms,"%dx%d",&a,&b)==2 && a>0 && b>0){ tw=a; th=b; } }
    int idx=0, best=0;
    for(uint32_t i=0;i<c.nmodes;i++){
        if((int)m[i].hd==tw && (int)m[i].vd==th){
            if(!best){ idx=(int)i; best=1; }
            if(m[i].vrefresh>=100){ idx=(int)i; break; }   /* 120 Гц приоритет */
        }
    }
    if(!best){ for(uint32_t i=0;i<c.nmodes;i++) if(m[i].hd==1440&&m[i].vd==3120){ idx=(int)i; break; } }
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

/* кадр: grim → PNG → пиксели */
static uint8_t *frame=NULL; static int fw=0,fh=0;
static int read_ppm(const char *path, int *w, int *h){
    FILE *f=fopen(path,"rb");
    if(!f) return -1;
    int mxv=0;
    /* grim пишет "P6 <w> <h> <max>\n" — читаем по полям, магия отдельно */
    char magic[3]={0};
    if(fscanf(f,"%2s %d %d %d",magic,w,h,&mxv)!=4){ fclose(f); return -1; }
    int c=fgetc(f);                            /* ровно один разделитель */
    size_t npx=(size_t)(*w)*(*h);
    uint8_t *rgb=malloc(npx*3);
    if(!rgb){ fclose(f); return -1; }
    if(fread(rgb,1,npx*3,f)!=npx*3){ free(rgb); fclose(f); return -1; }
    fclose(f);
    if(!frame || fw!=*w || fh!=*h){ free(frame); frame=malloc(npx*4); fw=*w; fh=*h; }
    if(!frame){ free(rgb); return -1; }
    uint8_t *d=frame; const uint8_t *s=rgb;
    for(size_t i=0;i<npx;i++){
        d[0]=s[0]; d[1]=s[1]; d[2]=s[2]; d[3]=255;
        d+=4; s+=3;
    }
    free(rgb);
    return 0;
}

static pid_t grim_pid=-1;
static int grab_start(const char *path){
    grim_pid=fork();
    if(grim_pid==0){
        int dn=open("/dev/null",O_WRONLY);
        if(dn>=0){dup2(dn,1);dup2(dn,2);}
        setenv("XDG_RUNTIME_DIR","/run/user/0",1);
        setenv("WAYLAND_DISPLAY","wayland-0",1);
        const char *sc=getenv("MOGEN_GRIM_SCALE");
        if(sc) execl("/usr/bin/grim","grim","-t","png","-s",sc,path,(char*)NULL);
        else   execl("/usr/bin/grim","grim","-t","png",path,(char*)NULL);
        _exit(127);
    }
    return grim_pid<0?-1:0;
}

static int grab(const char *path){
    pid_t p=fork();
    if(p==0){
        int dn=open("/dev/null",O_WRONLY);
        if(dn>=0){dup2(dn,1);dup2(dn,2);}
        setenv("XDG_RUNTIME_DIR","/run/user/0",1);
        setenv("WAYLAND_DISPLAY","wayland-0",1);
        /* снимаем сразу уменьшенный кадр: меньше работы и на grim, и на блиттере */
        const char *sc=getenv("MOGEN_GRIM_SCALE");
        if(sc) execl("/usr/bin/grim","grim","-t","png","-s",sc,path,(char*)NULL);
        else   execl("/usr/bin/grim","grim","-t","png",path,(char*)NULL);
        _exit(127);
    }
    int st=0; waitpid(p,&st,0);
    if(!WIFEXITED(st)||WEXITSTATUS(st)!=0) return -1;

    png_image img; memset(&img,0,sizeof img); img.version=PNG_IMAGE_VERSION;
    if(!png_image_begin_read_from_file(&img,path)) return -1;
    img.format=PNG_FORMAT_RGBA;
    size_t sz=PNG_IMAGE_SIZE(img);
    if(!frame||fw!=(int)img.width||fh!=(int)img.height){ free(frame); frame=malloc(sz); fw=img.width; fh=img.height; }
    if(!frame) return -1;
    if(!png_image_finish_read(&img,NULL,frame,0,NULL)){ png_image_free(&img); return -1; }
    return 0;
}

/* Поворот: картинку «роняем» на 90° влево (против часовой), как просил оператор.
   Логическая система панели: lx = 0..3119 (строка буфера), ly = 0..1439 (столбец).
   Физическая запись через putlog: px[lx*PITCH + (PW-1-ly)].
   Соответствие: логический (lx,ly) ← исходный кадр (x = 1439-ly, y = lx). */
static void blit(void){
    if(!frame||!fw||!fh) return;
    for(int lx=0; lx<PH; lx++){                 /* 0..3119 */
        uint32_t *d = px + (size_t)lx*PITCH;
        int sy = lx*fh/PH;                       /* масштаб по высоте кадра */
        const uint8_t *srcrow = frame + (size_t)sy*fw*4;
        for(int ly=0; ly<PW; ly++){              /* 0..1439 */
            int sx = (PW-1-ly)*fw/PW;
            const uint8_t *s = srcrow + sx*4;
            d[PW-1-ly] = C(s[0],s[1],s[2]);
        }
    }
}

static volatile sig_atomic_t stop=0;
static void on_term(int s){ (void)s; stop=1; }

int main(int argc,char**argv){
    const char *path = argc>1?argv[1]:"/dev/shm/phosh.png";
    const char *fill = getenv("MOGEN_FILL");
    if(drm_init()<0) return 1;
    if(!getenv("MOGEN_NODPMS")){
        if(dpms_on()<0) fprintf(stderr,"dpms on: %s\n",strerror(errno));
        usleep(120000);
        if(apply_crtc()<0) fprintf(stderr,"повторный setcrtc: %s\n",strerror(errno));
        else fprintf(stderr,"повторный setcrtc: ok\n");
    } else fprintf(stderr,"DPMS: не трогаем (панель уже включена)\n");
    signal(SIGTERM,on_term); signal(SIGINT,on_term);
    printf("phosh→DRM: %dx%d\n",PW,PH); fflush(stdout);
    if(fill){                       /* тест вывода: сплошной цвет */
        unsigned r=0,g=0,b=0; sscanf(fill,"%2x%2x%2x",&r,&g,&b);
        for(int y=0;y<PH;y++){ uint32_t*d=px+(size_t)y*PITCH; for(int x=0;x<PW;x++) d[x]=C(r,g,b); }
        printf("тест: залито %02x%02x%02x, панель %dx%d\n",r,g,b,PW,PH); fflush(stdout);
        while(!stop){ dpms_on(); sleep(1); }
        return 0;
    }
    int n=0; struct timespec t0,t1; clock_gettime(CLOCK_MONOTONIC,&t0);
    while(!stop){
        if(grab(path)==0){ blit(); n++; }
        if(!getenv("MOGEN_NODPMS") && (n%8)==0){ dpms_on(); apply_crtc(); }
        else usleep(150000);
        clock_gettime(CLOCK_MONOTONIC,&t1);
        double dt=(t1.tv_sec-t0.tv_sec)+(t1.tv_nsec-t0.tv_nsec)/1e9;
        if(dt>=5.0){
            printf("кадров: %d (%.1f fps)\n",n,n/dt); fflush(stdout);
            n=0; t0=t1;
        }
    }
    return 0;
}
