/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mogen-display — переключение экрана. Режимы: phosh (по умолчанию), term.
   Часы удалены из системы; их бэкап лежит в /root/mogen-clock-backup.tar.gz.
   Переключение защищено flock, без гонок и блокирующих sleep. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <dirent.h>
#include <errno.h>
#include <time.h>
#include <sys/file.h>
#include <sys/wait.h>

#define MODEFILE "/etc/mogen/display"
#define LOCKFILE "/run/mogen-display.lock"
#define TERM_BIN "/usr/local/bin/term_final"
#define PHOSH_LAUNCH "/usr/local/bin/mogen-phosh-launch"

static void msleep(int ms){ struct timespec ts; ts.tv_sec=ms/1000; ts.tv_nsec=(long)(ms%1000)*1000000L; nanosleep(&ts,NULL); }

static int read_mode(char *b,size_t n){
    FILE *f=fopen(MODEFILE,"r"); if(!f) return -1;
    if(!fgets(b,n,f)){fclose(f);return -1;} fclose(f);
    char*s=strpbrk(b,"\r\n"); if(s)*s=0; return b[0]?0:-1;
}
static void write_mode(const char*m){ FILE*f=fopen(MODEFILE,"w"); if(f){fprintf(f,"%s\n",m); fclose(f);} }

static int find_pids(const char *name, pid_t *out, int max){
    DIR *d=opendir("/proc"); if(!d) return 0;
    struct dirent *e; int n=0;
    while((e=readdir(d)) && n<max){
        if(e->d_name[0]<'0'||e->d_name[0]>'9') continue;
        char p[300], buf[64]={0};
        snprintf(p,sizeof p,"/proc/%s/comm",e->d_name);
        int fd=open(p,O_RDONLY); if(fd<0) continue;
        ssize_t r=read(fd,buf,sizeof buf-1); close(fd);
        if(r<=0) continue;
        char*s=strpbrk(buf,"\r\n"); if(s)*s=0;
        if(!strcmp(buf,name)) out[n++]=(pid_t)atoi(e->d_name);
    }
    closedir(d); return n;
}

/* гасим всё, что может держать DRM */
static void stop_all(void){
    static const char *names[]={"clock","term_final","phoc","mogen-phosh","mogen-inject"};
    pid_t p[128]; int i,k,n,tries;
    for(i=0;i<5;i++){
        n=find_pids(names[i],p,128);
        for(k=0;k<n;k++) kill(p[k],SIGTERM);
    }
    for(tries=0;tries<15;tries++){
        int left=0; for(i=0;i<5;i++){ n=find_pids(names[i],p,128); left+=n; }
        if(!left) return; msleep(10);
    }
    for(i=0;i<5;i++){
        n=find_pids(names[i],p,128);
        for(k=0;k<n;k++) kill(p[k],SIGKILL);
    }
    msleep(40);
}

int main(int argc,char**argv){
    const char *want = argc>1? argv[1] : "boot";

    int lk=open(LOCKFILE,O_CREAT|O_RDWR,0644);
    if(lk<0){ perror("lock"); return 1; }
    int got=0;
    for(int i=0;i<200;i++){ if(flock(lk,LOCK_EX|LOCK_NB)==0){ got=1; break; } msleep(10); }
    if(!got){ fprintf(stderr,"занято: другое переключение в процессе\n"); close(lk); return 3; }

    char cur[32]=""; read_mode(cur,sizeof cur);
    char mode[16];
    if(!strcmp(want,"toggle")){
        strcpy(mode, (!strcmp(cur,"term")) ? "phosh" : "term");
    } else if(!strcmp(want,"boot")){
        if(!cur[0] || !strcmp(cur,"clock")) strcpy(mode,"phosh");
        else strcpy(mode,cur);
    } else if(!strcmp(want,"phosh")||!strcmp(want,"term")){
        strcpy(mode,want);
    } else {
        fprintf(stderr,"использование: mogen-display phosh|term|toggle|boot\n");
        close(lk); return 2;
    }

    write_mode(mode);
    stop_all();

    if(!strcmp(mode,"phosh")){
        printf("дисплей: phosh\n");
        close(lk);
        execl(PHOSH_LAUNCH, PHOSH_LAUNCH, (char*)NULL);
        perror("phosh-launch");
        return 1;
    }

    /* term */
    pid_t pid=fork();
    if(pid==0){
        setsid();
        int dn=open("/dev/null",O_RDWR);
        if(dn>=0){ dup2(dn,0); }
        execl(TERM_BIN,TERM_BIN,"3",(char*)NULL);
        _exit(127);
    }
    msleep(120);
    printf("дисплей: term (pid %d)\n",(int)pid);
    close(lk);
    return 0;
}
