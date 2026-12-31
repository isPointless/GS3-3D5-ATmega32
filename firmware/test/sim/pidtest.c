/* Calls the original PID routine (flash 0x6BDA) and the C version with the same random sequences.
 * usage: pidtest your-1.16.bin   (build: ./build.sh)                                          */
#include <simavr/sim_avr.h>
#include <simavr/sim_core.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#define PROGMEM
#include "../../src/vitals/pid.h"
#include "../../src/core/settings.h"
settings_t settings;
static avr_t*a;
#define D a->data
static void pf(int adr,float f){memcpy(D+adr,&f,4);}
static int orig(int ch,int sp,int t,int win){
  int Y=0x700; pf(Y,0.0f);pf(Y+4,sp);pf(Y+8,t); D[28]=Y&255;D[29]=Y>>8;
  D[16]=ch;D[18]=win;D[19]=0;pf(20,settings.pid_band);
  int S=0x850; D[S]=0x7f;D[S-1]=0xff; /* return to 0x7fff words? use loop address */
  uint16_t ret=0x7ffe>>1; D[S-1]=ret>>8;D[S]=ret&255; D[0x5d]=(S-2)&255;D[0x5e]=(S-2)>>8; D[0x5f]=0;
  a->pc=0x6bda; a->state=cpu_Running; long n=0; while(a->pc!=0x7ffe&&n++<200000)a->pc=avr_run_one(a);
  if(n>=200000){printf("no return\n");exit(1);} return D[16];}
int main(int c,char**v){ static uint8_t f[32768];memset(f,255,sizeof f);FILE*p=fopen(v[1],"rb");fread(f,1,sizeof f,p);
  a=avr_make_mcu_by_name("atmega32");avr_init(a);a->log=0;avr_loadcode(a,f,sizeof f,0);a->codeend=32767;
  long total=0,bad=0,off1=0,inband=0;int hist[3]={0};
  for(int run=0;run<400;run++){ srand(run);
    int sp=800+rand()%530;settings.pid_band=run%4?50:10+rand()%190;
    if(run%2){settings.kp[1]=80;settings.ki[1]=15;settings.kd[1]=100;}else{settings.kp[1]=rand()%300;settings.ki[1]=rand()%100;settings.kd[1]=rand()%300;}
    pid_load_gains(); memset(D+0x3f0,0,16);pf(0x400,settings.kp[1]/10.f);pf(0x404,settings.ki[1]/100.f);pf(0x408,settings.kd[1]/10.f);
    int t=sp-80+rand()%60;
    for(int k=0;k<250;k++){int ch=k&1; if(!ch){t+=(rand()%5-2)*2; if(rand()%40==0)t=sp-90+rand()%180;}
      int o=orig(ch,sp,t,20),m=pid_on_time(ch,sp,t,20);total++;if(abs(sp-t)<=settings.pid_band)inband++;
      if(o!=m){bad++;if(abs(o-m)==1)off1++;if(bad<8)printf("run %d k %d ch %d sp %d t %d band %d: original %d, C %d\n",run,k,ch,sp,t,settings.pid_band,o,m);}}}
  printf("PID: %ld calls (%ld inside the PID band), %ld different, of which %ld by one step\n",total,inband,bad,off1);}
