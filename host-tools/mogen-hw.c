/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ══════════════════════════════════════════════════════════════
   mogen-hw — отчёт по доступному железу MOGEN OS (Debian на raven)
   Только чтение sysfs. Ничего не меняет, кроме аргумента "screen".
     mogen-hw            полный отчёт
     mogen-hw bat        батарея одной строкой
     mogen-hw temps      температуры
     mogen-hw json       JSON для скриптов
     mogen-hw screen on|off   включить/выключить панель (bl_power)
     mogen-hw watch N    писать отчёт в /run/mogen-hw.log каждые N секунд
   ══════════════════════════════════════════════════════════════ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <glob.h>
#include <dirent.h>
#include <time.h>
#include <sys/stat.h>

#define PS   "/sys/class/power_supply"
#define TH   "/sys/class/thermal"
#define BL   "/sys/class/backlight/panel0-backlight"

static int rd(const char *path, char *out, int n){
    out[0]=0;
    FILE *f=fopen(path,"r");
    if(!f) return -1;
    if(!fgets(out,n,f)){ fclose(f); return -1; }
    fclose(f);
    int l=(int)strlen(out);
    while(l>0 && (out[l-1]=='\n'||out[l-1]=='\r'||out[l-1]==' ')) out[--l]=0;
    return 0;
}
static long rdl(const char *path){
    char b[64]; if(rd(path,b,sizeof b)<0) return -1;
    return strtol(b,NULL,10);
}
static void ps_field(const char *dev,const char *fld,char *out,int n){
    char p[256]; snprintf(p,sizeof p,PS"/%s/%s",dev,fld);
    if(rd(p,out,n)<0) out[0]=0;
}
static long ps_num(const char *dev,const char *fld){
    char p[256]; snprintf(p,sizeof p,PS"/%s/%s",dev,fld); return rdl(p);
}

static void header(const char *t){
    printf("\n\033[1m%s\033[0m\n", t);
    for(int i=0;i<(int)strlen(t);i++) putchar('-');
    putchar('\n');
}
static int is_num(const char *s){ return s && *s; }

/* ── батарея ── */
static void battery(int full){
    char st[64],hl[64],tech[32];
    ps_field("battery","status",st,sizeof st);
    ps_field("battery","health",hl,sizeof hl);
    ps_field("battery","technology",tech,sizeof tech);
    long cap=ps_num("battery","capacity");
    long v  =ps_num("battery","voltage_now");
    long a  =ps_num("battery","current_now");
    long t  =ps_num("battery","temp");
    long cyc=ps_num("battery","cycle_count");
    long cc =ps_num("battery","charge_counter");
    long tad=ps_num("battery","time_to_empty_avg");
    long taf=ps_num("battery","time_to_full_now");
    long full_mah=ps_num("battery","charge_full");
    long des_mah =ps_num("battery","charge_full_design");

    if(!full){
        printf("bat %ld%% %s %s %ldmV %ldmA %ld.%ldC cyc=%ld\n",
               cap, st, hl[0]?hl:"?", v/1000, a/1000, t/10, labs(t%10), cyc);
        return;
    }
    header("Батарея");
    printf("  заряд          %ld%%  (%s, %s)\n", cap, st, hl);
    printf("  напряжение     %ld.%03ld В\n", v/1000000, (v/1000)%1000);
    printf("  ток            %+ld мА  (%s)\n", a/1000, a>=0?"заряд":"разряд");
    printf("  температура    %ld.%ld °C\n", t/10, labs(t%10));
    printf("  циклов         %ld\n", cyc);
    if(tad>0)  printf("  до разряда     %ld ч %02ld мин\n", tad/3600, (tad/60)%60);
    if(taf>0)  printf("  до заряда      %ld ч %02ld мин\n", taf/3600, (taf/60)%60);
    if(cc>0)   printf("  ёмкость        %.2f А·ч (полная %.0f мА·ч, номинал %.0f мА·ч)\n",
                      cc/1000000.0, full_mah/1000.0, des_mah/1000.0);
    printf("  технология     %s\n", tech[0]?tech:"?");
}

/* ── источники питания ── */
static void chargers(int full){
    glob_t g;
    if(glob(PS"/*",0,NULL,&g)!=0) return;
    if(full) header("Питание");
    for(size_t i=0;i<g.gl_pathc;i++){
        const char *path=g.gl_pathv[i];
        const char *name=strrchr(path,'/'); if(!name) continue; name++;
        char o[32],s[32];
        char p[300];
        snprintf(p,sizeof p,"%s/online",path); int has_o=(rd(p,o,sizeof o)==0);
        snprintf(p,sizeof p,"%s/status",path); int has_s=(rd(p,s,sizeof s)==0);
        if(!has_o && !has_s) continue;
        long v=0,a=0;
        snprintf(p,sizeof p,"%s/voltage_now",path); v=rdl(p);
        snprintf(p,sizeof p,"%s/current_now",path); a=rdl(p);
        if(full){
            printf("  %-32s %s%s%s", name,
                   has_o?o:"", (has_o&&has_s)?" / ":"", has_s?s:"");
            if(v>0) printf("  %ld.%02ld В", v/1000000,(v/10000)%100);
            if(a!=0) printf("  %+ld мА", a/1000);
            putchar('\n');
        }
    }
    globfree(&g);
}

/* ── температуры ── */
static void temps(int full){
    glob_t g;
    if(glob(TH"/thermal_zone*",0,NULL,&g)!=0) return;
    if(full) header("Температуры");
    for(size_t i=0;i<g.gl_pathc;i++){
        char t[64],p[300];
        snprintf(p,sizeof p,"%s/type",g.gl_pathv[i]);
        if(rd(p,t,sizeof t)<0) continue;
        snprintf(p,sizeof p,"%s/temp",g.gl_pathv[i]);
        long v=rdl(p);
        if(v<=0) continue;
        /* фильтр: реальные датчики 3..150 °C; всё прочее — счётчики (cycle, soc) */
        if(v<3000 || v>150000) continue;
        if(full) printf("  %-24s %ld.%ld °C\n", t, v/1000, (v/100)%10);
        else     printf("%s=%ld.%ld ", t, v/1000, (v/100)%10);
    }
    globfree(&g);
    if(!full) putchar('\n');
}

/* ── экран ── */
static void display(int full){
    long br=rdl(BL"/brightness"), mx=rdl(BL"/max_brightness"), pw=rdl(BL"/bl_power");
    char en[32],md[64];
    rd("/sys/class/drm/card0-DSI-1/enabled",en,sizeof en);
    rd("/sys/class/drm/card0-DSI-1/modes",md,sizeof md);
    if(!full){ printf("disp %s %s ярк=%ld/%ld bl_power=%ld\n",en,md,br,mx,pw); return; }
    header("Экран");
    printf("  DRM            %s   режим %s\n", en[0]?en:"?", md);
    printf("  яркость        %ld из %ld = %ld%%\n", br,mx, mx>0?br*100/mx:0);
    printf("  bl_power       %ld (%s)\n", pw, pw?"выключен":"включён");
    char m[16]; rd("/etc/mogen/display",m,sizeof m);
    printf("  режим экрана   %s\n", m[0]?m:"clock");
}

/* ── процессы показа ── */
static long count_comm(const char *want){
    DIR *d=opendir("/proc"); if(!d) return -1;
    struct dirent *e; long n=0;
    while((e=readdir(d))){
        if(e->d_name[0]<'0'||e->d_name[0]>'9') continue;
        char p[64],c[32];
        snprintf(p,sizeof p,"/proc/%s/comm",e->d_name);
        if(rd(p,c,sizeof c)==0 && strcmp(c,want)==0) n++;
    }
    closedir(d);
    return n;
}

/* ── система ── */
static void system_info(void){
    header("Система");
    char b[256];
    if(rd("/proc/uptime",b,sizeof b)==0) printf("  uptime         %ld с\n", strtol(b,NULL,10));
    if(rd("/proc/loadavg",b,sizeof b)==0) printf("  load average   %s\n", b);
    long mem=0,av=0;
    FILE *f=fopen("/proc/meminfo","r");
    if(f){
        char line[128];
        while(fgets(line,sizeof line,f)){
            if(!strncmp(line,"MemTotal:",9)) mem=strtol(line+9,NULL,10);
            if(!strncmp(line,"MemAvailable:",13)) av=strtol(line+13,NULL,10);
        }
        fclose(f);
        if(mem) printf("  память         %.1f ГиБ всего, %.1f ГиБ доступно\n", mem/1048576.0, av/1048576.0);
    }
    printf("  дисплей        clock=%ld term=%ld\n", count_comm("clock"), count_comm("term_final"));
    char ip[64]=""; rd("/sys/class/net/usb0/operstate",ip,sizeof ip);
    printf("  usb0           %s\n", ip[0]?ip:"нет");
    FILE *r=fopen("/proc/net/route","r");
    if(r){
        char line[256];
        while(fgets(line,sizeof line,r)){
            if(strncmp(line,"usb0",4)==0){
                unsigned long gw=0; int fl=0;
                if(sscanf(line,"%*s %*x %lx %*x %*x %*x %*x %*x %*d %*d %*d",&gw,&fl)==2 && gw){
                    printf("  шлюз           %lu.%lu.%lu.%lu\n",
                           gw&0xFF,(gw>>8)&0xFF,(gw>>16)&0xFF,(gw>>24)&0xFF);
                }
                break;
            }
        }
        fclose(r);
    }
    char ns[128]=""; 
    FILE *rv=fopen("/etc/resolv.conf","r");
    if(rv){ char l[128]; while(fgets(l,sizeof l,rv)){ if(!strncmp(l,"nameserver",10)){ sscanf(l,"nameserver %127s",ns); break; } } fclose(rv); }
    printf("  DNS            %s\n", ns[0]?ns:"?");
}

/* ── JSON ── */
static void json(void){
    char st[64]; ps_field("battery","status",st,sizeof st);
    printf("{\"uptime\":%ld,\"battery\":{\"capacity\":%ld,\"status\":\"%s\",\"voltage_mv\":%ld,"
           "\"current_ma\":%ld,\"temp_c\":%.1f,\"cycles\":%ld},\"thermal\":{",
           rdl("/proc/uptime"), ps_num("battery","capacity"), st,
           ps_num("battery","voltage_now")/1000, ps_num("battery","current_now")/1000,
           ps_num("battery","temp")/10.0, ps_num("battery","cycle_count"));
    glob_t g; int first=1;
    if(glob(TH"/thermal_zone*",0,NULL,&g)==0){
        for(size_t i=0;i<g.gl_pathc;i++){
            char t[64],p[300]; snprintf(p,sizeof p,"%s/type",g.gl_pathv[i]);
            if(rd(p,t,sizeof t)<0) continue;
            snprintf(p,sizeof p,"%s/temp",g.gl_pathv[i]);
            long v=rdl(p); if(v<3000||v>150000) continue;
            printf("%s\"%s\":%.1f", first?"":",", t, v/1000.0); first=0;
        }
        globfree(&g);
    }
    printf("},\"display\":{\"brightness\":%ld,\"max\":%ld,\"bl_power\":%ld}}\n",
           rdl(BL"/brightness"), rdl(BL"/max_brightness"), rdl(BL"/bl_power"));
}

/* ── управление экраном ── */
static int screen_set(int off){
    FILE *f=fopen(BL"/bl_power","w");
    if(!f){ perror("bl_power"); return 1; }
    fprintf(f,"%d\n", off?1:0);
    fclose(f);
    printf("экран: %s\n", off?"выключен":"включён");
    return 0;
}

static void report(void){
    printf("\033[1mMOGEN OS — железо\033[0m\n================"); 
    time_t t=time(NULL); struct tm tm; localtime_r(&t,&tm);
    printf("=========\n%04d-%02d-%02d %02d:%02d:%02d\n",
           tm.tm_year+1900,tm.tm_mon+1,tm.tm_mday,tm.tm_hour,tm.tm_min,tm.tm_sec);
    battery(1);
    chargers(1);
    temps(1);
    display(1);
    system_info();
    putchar('\n');
}

int main(int argc,char**argv){
    const char *a = argc>1?argv[1]:"";
    if(!strcmp(a,"bat")){ battery(0); return 0; }
    if(!strcmp(a,"temps")){ temps(0); return 0; }
    if(!strcmp(a,"disp")){ display(0); return 0; }
    if(!strcmp(a,"json")){ json(); return 0; }
    if(!strcmp(a,"screen")){
        const char *v = argc>2?argv[2]:"";
        if(!strcmp(v,"off")) return screen_set(1);
        if(!strcmp(v,"on"))  return screen_set(0);
        fprintf(stderr,"использование: mogen-hw screen on|off\n"); return 2;
    }
    if(!strcmp(a,"watch")){
        int sec = argc>2?atoi(argv[2]):60; if(sec<1) sec=60;
        for(;;){
            FILE *f=fopen("/run/mogen-hw.log","a");
            if(f){ fprintf(f,"\n===== %ld =====\n",(long)time(NULL)); fclose(f); }
            fflush(stdout);
            char cmd[256]; snprintf(cmd,sizeof cmd,"/usr/local/bin/mogen-hw >> /run/mogen-hw.log 2>&1");
            if(system(cmd)!=0){}
            sleep(sec);
        }
    }
    report();
    return 0;
}
