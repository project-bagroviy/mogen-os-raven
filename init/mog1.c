/* SPDX-License-Identifier: GPL-3.0-or-later */
// mog1_v76.c — MOG-1 PID1 ФИНАЛ: SMC маскирует APC Watchdog → живём вечно.
// wdt_disable.ko: arm_smccc_smc(0x82000504) → mask_reset + cnt_en off.
// UFS модули пропущены (FMP panic), Debian попытаемся если UFS появится.
#define _GNU_SOURCE
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <signal.h>
#include <dirent.h>

static int kfd=-1, wd0=-1, wd1=-1, lfd=-1;
static long long loff=0;
#define MISC_OFF (960*1024)
static void K(const char*fmt,...){
    char b[350], line[400]; va_list a;
    va_start(a,fmt); vsnprintf(b,sizeof b,fmt,a); va_end(a);
    if(kfd>=0) dprintf(kfd,"<0>MOG1: %s\n",b);
    int n=snprintf(line,sizeof line,"%s\n",b);
    if(lfd>=0){ if(pwrite(lfd,line,n,MISC_OFF+loff)==n) loff+=n; }
}
static void M(const char*p,mode_t m){if(mkdir(p,m)&&errno!=EEXIST){}}
static void N(const char*p,mode_t m,int j,int i){if(mknod(p,m,makedev(j,i))&&errno!=EEXIST){}}
static int is_mounted(const char *mp){
    FILE*f=fopen("/proc/mounts","r");char l[512];int r=0;
    if(!f)return 0;
    while(fgets(l,sizeof l,f)){char d[256];if(sscanf(l,"%*s %255s",d)==1){if(!strcmp(d,mp)){r=1;break;}}}
    fclose(f);return r;
}
static int has_sda(void){
    FILE*f=fopen("/proc/partitions","r");char line[256];int r=0;
    if(!f)return 0;
    while(fgets(line,sizeof line,f)) if(strstr(line,"sda")){r=1;break;}
    fclose(f);return r;
}
static int mod_loaded(const char*base){
    char p[300]; snprintf(p,sizeof p,"/sys/module/%s",base);
    return access(p,F_OK)==0;
}
static void load_modules(void){
    FILE*f=fopen("/lib/modules/modules.load","r");
    char line[256],path[320],base[256];
    char *names[256]; int nmod=0,i,pass;
    if(!f){K("mod: list FAIL");return;}
    while(nmod<256 && fgets(line,sizeof line,f)){
        char*nl; nl=strchr(line,'\n'); if(nl)*nl=0;
        nl=strchr(line,'\r'); if(nl)*nl=0;
        if(!line[0]||line[0]=='#')continue;
        names[nmod]=strdup(line); nmod++;
    }
    fclose(f);
    /* /dev/dma_heap: mali_pixel ждёт heap'ы, иначе GPU откладывается навсегда.
       devtmpfs их не публикует — создаём узлы до загрузки модулей. */
    {
        DIR *hd=opendir("/sys/class/dma_heap");
        if(hd){
            struct dirent *he; mkdir("/dev/dma_heap",0755);
            while((he=readdir(hd))){
                if(he->d_name[0]=='.') continue;
                char dp[256], p2[320], buf[32]={0};
                snprintf(dp,sizeof dp,"/sys/class/dma_heap/%s/dev",he->d_name);
                int fd=open(dp,O_RDONLY);
                if(fd<0) continue;
                int r=(int)read(fd,buf,sizeof buf-1); close(fd);
                if(r<=0) continue;
                unsigned maj=0,mi=0;
                if(sscanf(buf,"%u:%u",&maj,&mi)!=2) continue;
                snprintf(p2,sizeof p2,"/dev/dma_heap/%s",he->d_name);
                if(access(p2,F_OK)==0) continue;
                mknod(p2,S_IFCHR|0600,makedev(maj,mi));
            }
            closedir(hd);
            K("B: dma_heap узлы созданы");
        }
    }
    K("mod: %d in list",nmod);
    for(pass=0; pass<6; pass++){
        int loaded=0;
        for(i=0;i<nmod;i++){
            char*sl=strrchr(names[i],'/');
            strcpy(base, sl?sl+1:names[i]);
            { char*dot=strrchr(base,'.'); if(dot)*dot=0; }
            if(mod_loaded(base)) continue;
            /* ufs-pixel-fips140 — с use_hw_keys=false; ufs-exynos-gs патченный */
            { size_t blen=strlen(base);
              if(blen>3&&!strcmp(base+blen-3,".ko")) snprintf(path,sizeof path,"/lib/modules/%s",base);
              else snprintf(path,sizeof path,"/lib/modules/%s.ko",base); }
            { int fl[]={2,0,3,1},fi;
              for(fi=0;fi<4;fi++){
                int fd=open(path,O_RDONLY|O_CLOEXEC),rc;
                if(fd<0)break;
                lseek(fd,0,SEEK_SET);
                const char *opts="";
                if(strstr(base,"ufs-pixel-fips140")) opts="fips_first_lba=30086 fips_last_lba=30597 fips_lu=0 use_hw_keys=false";
                /* AOC: без этого флага aoc_core не грузит aoc.bin и звук не стартует */
                if(!strcmp(base,"aoc_core")) opts="aoc_autoload_firmware=Y";
                rc=(int)syscall(SYS_finit_module,fd,opts,fl[fi]);
                close(fd);
                if(rc==0||errno==EEXIST){loaded++;break;}
              }
            }
        }
        K("mod: pass %d loaded=%d",pass,loaded);
        if(loaded==0)break;
    }
    K("mod: DONE sda=%s", has_sda()?"YES":"NO");
}
static void wd_open(void){
    N("/dev/watchdog0",S_IFCHR|0600,239,0);
    N("/dev/watchdog1",S_IFCHR|0600,239,1);
    wd0=open("/dev/watchdog0",O_WRONLY|O_CLOEXEC);
    wd1=open("/dev/watchdog1",O_WRONLY|O_CLOEXEC);
    K("wd: open 239:0=%d 239:1=%d",wd0,wd1);
}
static void wd_kick(void){
    if(wd0>=0){if(write(wd0,"1",1)<0){}}
    if(wd1>=0){if(write(wd1,"1",1)<0){}}
}


/* === USB gadget (ECM) с нуля через configfs === */
static int wfile(const char*p,const char*v){
    int f=open(p,O_WRONLY|O_CLOEXEC); int r;
    if(f<0) return -errno;
    r=(write(f,v,strlen(v))>0)?0:-errno; close(f); return r;
}
static int mkdir_p(const char*p){ if(mkdir(p,0755)==0||errno==EEXIST)return 0; return -errno; }
static void setup_usb(void){
    const char *cfg="/sys/kernel/config";
    K("USB: start");
    mkdir("/sys/kernel/config",0755);
    if(mount("configfs",cfg,"configfs",0,NULL)!=0 && errno!=EBUSY){
        K("USB: configfs mount FAIL e=%d",errno); return;
    }
    mkdir_p("/sys/kernel/config/usb_gadget");
    mkdir_p("/sys/kernel/config/usb_gadget/g1");
    wfile("/sys/kernel/config/usb_gadget/g1/idVendor","0x18d1");
    wfile("/sys/kernel/config/usb_gadget/g1/idProduct","0x4ee7");
    mkdir_p("/sys/kernel/config/usb_gadget/g1/strings/0x409");
    wfile("/sys/kernel/config/usb_gadget/g1/strings/0x409/serialnumber","MOGEN0001");
    wfile("/sys/kernel/config/usb_gadget/g1/strings/0x409/manufacturer","MOGEN");
    wfile("/sys/kernel/config/usb_gadget/g1/strings/0x409/product","MOG-1 Debian");
    mkdir_p("/sys/kernel/config/usb_gadget/g1/functions/ecm.usb0");
    wfile("/sys/kernel/config/usb_gadget/g1/functions/ecm.usb0/dev_addr","a2:87:9b:1d:0e:01");
    wfile("/sys/kernel/config/usb_gadget/g1/functions/ecm.usb0/host_addr","a2:87:9b:1d:0e:02");
    mkdir_p("/sys/kernel/config/usb_gadget/g1/configs/b.1");
    mkdir_p("/sys/kernel/config/usb_gadget/g1/configs/b.1/strings/0x409");
    wfile("/sys/kernel/config/usb_gadget/g1/configs/b.1/strings/0x409/configuration","ECM");
    if(symlink("/sys/kernel/config/usb_gadget/g1/functions/ecm.usb0",
               "/sys/kernel/config/usb_gadget/g1/configs/b.1/f1")!=0 && errno!=EEXIST)
        K("USB: symlink FAIL e=%d",errno);
    /* найти UDC */
    { DIR*d=opendir("/sys/class/udc"); char udc[64]="";
      if(d){ struct dirent*de;
        while((de=readdir(d))){ if(de->d_name[0]!='.'){ strncpy(udc,de->d_name,sizeof udc-1); break; } }
        closedir(d);
      }
      if(udc[0]){
        wfile("/sys/kernel/config/usb_gadget/g1/UDC",udc);
        K("USB: UDC bound to %s",udc);
      } else K("USB: no UDC found");
    }
    /* ждём usb0 и поднимаем */
    { int i; for(i=0;i<40;i++){ if(access("/sys/class/net/usb0",F_OK)==0)break; usleep(50000); }
      if(access("/sys/class/net/usb0",F_OK)==0){
        K("USB: usb0 появился");
      } else K("USB: usb0 НЕ появился");
    }
}


/* === настройка IP на usb0 через ioctl === */
#include <net/if.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
static void set_ip(const char *ifname, const char *ip, const char *mask){
    int s=socket(AF_INET,SOCK_DGRAM,0);
    struct ifreq ifr;
    struct sockaddr_in *sin=(struct sockaddr_in*)&ifr.ifr_addr;
    if(s<0) return;
    memset(&ifr,0,sizeof ifr);
    strncpy(ifr.ifr_name,ifname,IFNAMSIZ-1);
    sin->sin_family=AF_INET;
    inet_pton(AF_INET,ip,&sin->sin_addr);
    ioctl(s,SIOCSIFADDR,&ifr);
    memset(&ifr.ifr_addr,0,sizeof ifr.ifr_addr);
    sin->sin_family=AF_INET;
    inet_pton(AF_INET,mask,&sin->sin_addr);
    ioctl(s,SIOCSIFNETMASK,&ifr);
    ioctl(s,SIOCGIFFLAGS,&ifr);
    ifr.ifr_flags |= IFF_UP|IFF_RUNNING;
    ioctl(s,SIOCSIFFLAGS,&ifr);
    close(s);
    K("USB: usb0 up 192.168.7.2/24");
}

int main(void){
    int fl[]={2,0,3,1}, fi;
    M("/dev",0755);
    N("/dev/null",S_IFCHR|0666,1,3); N("/dev/zero",S_IFCHR|0666,1,5);
    N("/dev/random",S_IFCHR|0666,1,8); N("/dev/urandom",S_IFCHR|0666,1,9);
    N("/dev/kmsg",S_IFCHR|0600,1,11); N("/dev/console",S_IFCHR|0600,5,1);
    N("/dev/tty",S_IFCHR|0666,5,0);
    M("/dev/pts",0755); M("/dev/block",0755);
    kfd=open("/dev/kmsg",O_WRONLY|O_CLOEXEC);
    M("/proc",0755); if(!is_mounted("/proc"))mount("proc","/proc","proc",0,NULL);
    M("/sys",0755);  if(!is_mounted("/sys"))mount("sysfs","/sys","sysfs",0,NULL);
    K("=== v76 START (SMC watchdog mask) pid=%d ===",(int)getpid());

    /* ГЛАВНОЕ: SMC маскирует APC Watchdog */
    for(fi=0;fi<4;fi++){
        int fd=open("/wdt_disable.ko",O_RDONLY|O_CLOEXEC),rc;
        if(fd<0){K("wdt open fail");break;}
        lseek(fd,0,SEEK_SET);
        rc=(int)syscall(SYS_finit_module,fd,"",fl[fi]);
        close(fd);
        if(rc==0){K("A: wdt_disable LOADED f=%d",fl[fi]);break;}
        if(errno==EEXIST){K("A: wdt exists");break;}
        K("A: wdt f=%d fail e=%d",fl[fi],errno);
    }
    K("B: wdt module %s", access("/sys/module/wdt_disable",F_OK)==0?"LOADED":"ABSENT");

    /* кормление как страховка */
    wd_open(); wd_kick();

    /* модули (пропуская UFS FMP) */
    load_modules();

    setup_usb();
    { int i; for(i=0;i<60;i++){ if(access("/sys/class/net/usb0",F_OK)==0)break; usleep(50000); }
      if(access("/sys/class/net/usb0",F_OK)==0) set_ip("usb0","192.168.7.2","255.255.255.0");
      else K("USB: usb0 так и не появился");
    }

    /* ЛОГ В MISC (UFS уже поднят) */
    N("/dev/block/sda3",S_IFBLK|0600,8,3);
    lfd=open("/dev/block/sda3",O_RDWR|O_CLOEXEC|O_SYNC);
    K("MISC: fd=%d e=%d",lfd,errno);
    if(lfd>=0){ char z[64]={0}; pwrite(lfd,z,64,MISC_OFF); loff=0; }

    /* Debian если UFS появился */
    if(has_sda()){
        N("/dev/block/sda27",S_IFBLK|0600,259,11);
        M("/newroot",0755);
        if(mount("/dev/block/sda27","/newroot","ext4",0,NULL)==0){
            K("C: Debian MOUNTED");
            /* ДИАГНОСТИКА */
            { int a1=access("/newroot/sbin",F_OK);
              int a2=access("/newroot/sbin/init",F_OK);
              int a3=access("/newroot/lib/systemd/systemd",F_OK);
              int a4=access("/newroot/etc",F_OK);
              K("DIAG: sbin=%d init=%d systemd=%d etc=%d",a1,a2,a3,a4);
              { DIR*d=opendir("/newroot");
                if(d){ struct dirent*de; int cnt=0; char names[200]="";
                  while((de=readdir(d))&&cnt<8){ if(cnt)strncat(names,",",sizeof names-strlen(names)-1);
                    strncat(names,de->d_name,sizeof names-strlen(names)-1); cnt++; }
                  closedir(d); K("DIAG: root entries: %s",names);
                } else K("DIAG: opendir FAIL e=%d",errno); }
            }
            if(access("/newroot/lib/systemd/systemd",F_OK)==0){
                M("/newroot/dev",0755);M("/newroot/proc",0755);M("/newroot/sys",0755);
                M("/newroot/run",0755);M("/newroot/tmp",01777);M("/newroot/dev/pts",0755);
                N("/newroot/dev/null",S_IFCHR|0666,1,3);
                N("/newroot/dev/console",S_IFCHR|0600,5,1);
                N("/newroot/dev/tty",S_IFCHR|0666,5,0);
                N("/newroot/dev/zero",S_IFCHR|0666,1,5);
                N("/newroot/dev/random",S_IFCHR|0666,1,8);
                N("/newroot/dev/urandom",S_IFCHR|0666,1,9);
                /* ПОЛНЫЙ набор монтирований для systemd */
                M("/newroot/run",0755); M("/newroot/tmp",01777);
                M("/newroot/dev/shm",01777); M("/newroot/dev/pts",0755);
                M("/newroot/sys/fs/cgroup",0755);
                mount("tmpfs","/newroot/run","tmpfs",0,"mode=755");
                mount("tmpfs","/newroot/tmp","tmpfs",0,"mode=1777");
                mount("tmpfs","/newroot/dev/shm","tmpfs",0,"mode=1777");
                mount("devpts","/newroot/dev/pts","devpts",0,"mode=620,ptmxmode=666");
                mount("cgroup2","/newroot/sys/fs/cgroup","cgroup2",0,NULL);
                K("D0: systemd mounts done (run/tmp/shm/pts/cgroup2)");
                /* КОПИРУЕМ терминал в Debian (до switch_root) */
                { int src=open("/term_final",O_RDONLY), dst;
                  if(src>=0){
                    dst=open("/newroot/usr/local/bin/term_final",O_WRONLY|O_CREAT|O_TRUNC,0755);
                    if(dst>=0){ char b[8192]; int n; while((n=read(src,b,sizeof b))>0) write(dst,b,n); close(dst); }
                    close(src);
                    K("T0: term_final скопирован в Debian");
                  } else K("T0: term_final не найден в ramdisk");
                }
                K("D: switch_root");
                if(chdir("/newroot")==0 && mount(".","/",NULL,MS_MOVE,NULL)==0){
                    chroot(".");
                    /* ПОСЛЕ chroot — монтируем proc/sys/dev для Debian */
                    M("/proc",0755); M("/sys",0755); M("/run",0755);
                    M("/dev/pts",0755); M("/dev/shm",01777); M("/sys/fs/cgroup",0755);
                    mount("proc","/proc","proc",0,NULL);
                    mount("sysfs","/sys","sysfs",0,NULL);
                    /* devtmpfs: иначе /dev/null и др. остаются обычными файлами */
                    mount("devtmpfs","/dev","devtmpfs",0,"mode=0755");
                    mount("tmpfs","/run","tmpfs",0,"mode=755");
                    mount("devpts","/dev/pts","devpts",0,"mode=620,ptmxmode=666");
                    mount("tmpfs","/dev/shm","tmpfs",0,"mode=1777");
                    mount("cgroup2","/sys/fs/cgroup","cgroup2",0,NULL);
                    K("H2: post-chroot mounts OK");
                    /* СЕТЬ + ЧАСЫ: /usr/local/bin/mogen-boot.sh */
                    { pid_t bp=fork();
                      if(bp==0){
                        int df=open("/dev/null",O_RDWR);
                        if(df>=0){dup2(df,0);dup2(df,1);dup2(df,2);}
                        char*const av[]={(char*)"/bin/sh",(char*)"-c",(char*)"/usr/local/bin/mogen-boot.sh",NULL};
                        char*const ev[]={(char*)"PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin",(char*)"HOME=/root",NULL};
                        execve("/bin/sh",av,ev);
                        _exit(127);
                      }
                      K("N: mogen-boot.sh pid=%d",(int)bp);
                    }
                    /* ДИСПЛЕЙ: mogen-display boot → clock (по умолчанию) или term
                       выбор хранится в /etc/mogen/display, меняется на ходу */
                    { pid_t tp=fork();
                      if(tp==0){
                        int df=open("/dev/null",O_RDWR);
                        if(df>=0){dup2(df,0);dup2(df,1);dup2(df,2);}
                        char*const av[]={(char*)"/bin/sh",(char*)"-c",(char*)"/usr/local/bin/mogen-display boot",NULL};
                        char*const ev[]={(char*)"PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin",(char*)"HOME=/root",NULL};
                        execve("/bin/sh",av,ev);
                        _exit(127);
                      }
                      K("T: mogen-display boot pid=%d",(int)tp);
                    }

                    /* MOG-1 остаётся PID 1, запускаем sshd напрямую в Debian */
                    K("E: fork sshd, MOG-1 остаётся PID1");
                    M("/run/sshd",0755);
                    { pid_t p=fork();
                      if(p==0){
                        signal(SIGHUP,SIG_IGN);
                        /* лог sshd в файл */
                        int f=open("/var/log/mog-sshd.log",O_WRONLY|O_CREAT|O_TRUNC,0644);
                        if(f>=0){ dup2(f,1); dup2(f,2); }
                        char*const av[]={(char*)"/usr/sbin/sshd",(char*)"-D",(char*)"-e",NULL};
                        char*const ev[]={(char*)"HOME=/root",(char*)"TERM=linux",
                          (char*)"PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin",NULL};
                        execve("/usr/sbin/sshd",av,ev);
                        _exit(127);
                      }
                      K("F: sshd child pid=%d (лог в /var/log/mog-sshd.log)",(int)p);
                      sleep(3);
                    }
                } else K("D: switch_root FAIL");
            }
        } else K("C: mount fail e=%d",errno);
    } else K("C: no sda (UFS skipped)");

    K("F: STAY AS PID1 — watchdog masked by SMC");
    { int t=0;
      for(;;){ t++; if(t%20==0) K("G: alive tick=%d",t);
        wd_kick(); int st; waitpid(-1,&st,WNOHANG); sleep(3); }
    }
    return 0;
}
