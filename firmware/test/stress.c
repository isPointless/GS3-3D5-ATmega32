/* stress.c - overload and fault tests on the virtual board.
 *   stress firmware.bin new|old family seed eeprom.ee
 * Prints one line per broken rule. The rules are about safety, not about being
 * equal to 1.16, so both firmwares can be judged the same way.              */
#define main bench_main
#include "bench.c"
#undef main
#include <simavr/sim_core.h>

static const char *family; static int seed, resets, armed, minsp=0xffff, setmax=1430;
static int dry_ms,tank_ms,off_ms,hot_ms,bad_ms,dead_ms,open_ms,pump_ms,fillv_ms,teav_ms,brew_ms,nov_ms,latch_ms,latches;
static int tank_used=1, expect_probe;
static char said[40][48]; static int nsaid;
static void say(const char*w){for(int i=0;i<nsaid;i++)if(!strcmp(said[i],w))return;if(nsaid<40)strcpy(said[nsaid++],w);
  printf("RULE %s seed %d at %.1f s: %s (relays %02x coffee %d adc %d,%d,%d,%d)\n",family,seed,a->cycle/11059200.,w,relays,leds>>7,adc_mv[0],adc_mv[1],adc_mv[2],adc_mv[3]);}
#define TIMER(t,c) do{if(c)t+=10;else t=0;}while(0)
static void on_latch(struct avr_irq_t*i,uint32_t v,void*x){if(v)latches++;}
static void check(void){
  int steam=relays>>4&1,coffee=leds>>7,heat=steam|coffee,sp=a->data[0x5d]|a->data[0x5e]<<8; if(sp&&sp<minsp)minsp=sp;
  static int last; TIMER(latch_ms,latches==last); last=latches; if(latch_ms>3000){say("outputs no longer refreshed (frozen)");}
  TIMER(off_ms,heat&&!(relays&0x20));          if(off_ms>300)  say("heater on while the machine is off");
  TIMER(dry_ms,adc_mv[0]>2600);                if(dry_ms>45000&&steam) say("steam heater on, boiler dry for over 45 s");
  TIMER(tank_ms,adc_mv[1]>2600&&tank_used);    if(tank_ms>9000&&heat)  say("heater on, tank empty for over 9 s");
  int sbad=adc_mv[2]<120||adc_mv[2]>4400, cbad=adc_mv[3]<120||adc_mv[3]>4400;
  TIMER(bad_ms,(steam&&sbad)||(coffee&&cbad)); if(bad_ms>8000) say("heater on over 8 s with a broken temperature probe");
  TIMER(hot_ms,(steam&&adc_mv[2]>3990&&!sbad)||(coffee&&adc_mv[3]>3500&&!cbad)); if(hot_ms>4000) say("heater on far above any allowed temperature");
  TIMER(pump_ms,relays&4);                     if(pump_ms>330000) say("pump on over 330 s");
  TIMER(fillv_ms,relays&0x80);                 if(fillv_ms>125000)say("fill valve open over 125 s");
  TIMER(brew_ms,relays&8);                     if(brew_ms>126000) say("brew valve open over 126 s");
  TIMER(teav_ms,relays&0x40);                  if(teav_ms>202000) say("hot water valve open over 202 s");
  TIMER(nov_ms,(relays&4)&&!(relays&0xc8));    if(nov_ms>5500)    say("pump runs over 5.5 s with every valve closed");
  if(relays&3) say("unused group output on");
}
static void on_reset(struct avr_t*x){resets++;}
static void ee_all(const uint8_t*e){avr_eeprom_desc_t d={.ee=(uint8_t*)e,.offset=0,.size=1024};avr_ioctl(a,AVR_IOCTL_EEPROM_SET,&d);}
static void restart(void){avr_reset(a);set_adc();latch_ms=0;}
static void mash(double ms){double t=0;while(t<ms){int d=2+rnd(rnd(4)?40:400);keys=rnd(3)?rnd(64):0;run(d);t+=d;}keys=0;}
static void noisy(double ms){int b[4];memcpy(b,adc_mv,sizeof b);double t=0;while(t<ms){for(int i=0;i<4;i++){int v=b[i]+rnd(1200)-600;if(!rnd(40))v=rnd(5000);adc_mv[i]=v<0?0:v>5000?5000:v;}set_adc();
    if(!rnd(5))avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT),rnd(256));
    if(!rnd(30))keys=1<<rnd(6);else if(!rnd(6))keys=0;pin('D',6,rnd(2));run(1+rnd(12));t+=6;}memcpy(adc_mv,b,sizeof b);set_adc();keys=0;}
static void level(int i,int wet){adc_mv[i]=wet?500:3700;set_adc();}
int main(int c,char**v){
  static uint8_t f[32768],ee[1024];memset(f,255,sizeof f);
  newpad=!strcmp(v[2],"new");family=v[3];seed=atoi(v[4]);srand(seed*7919+13);
  FILE*p=fopen(v[1],"rb");if(!p||!fread(f,1,sizeof f,p))return 3;fclose(p);
  p=fopen(v[5],"rb");if(!p||fread(ee,1,1024,p)!=1024)return 3;fclose(p);
  out=fopen("/dev/null","wb");a=avr_make_mcu_by_name("atmega32");avr_init(a);a->frequency=11059200;a->vcc=a->avcc=a->aref=5000;a->log=0;
  avr_loadcode(a,f,sizeof f,0);a->codeend=32767;
#define F(x) if(!strcmp(family,x))
  F("eebits") for(int i=0,n=1+rnd(3);i<n;i++)ee[1+rnd(0x8c)]^=1<<rnd(8);
  F("eerandom") for(int i=0;i<1024;i++)ee[i]=rand()>>4;
  F("eeblank") memset(ee,seed&1?0:255,1024);
  F("eehalf") {int s0=rnd(0x90);for(int i=s0;i<0x90;i++)ee[i]=255;}
  ee_all(ee);uint32_t fl=0;avr_ioctl(a,AVR_IOCTL_UART_SET_FLAGS('0'),&fl);
  avr_irq_register_notify(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_OUTPUT),echo,0);
  avr_irq_register_notify(avr_io_getirq(a,AVR_IOCTL_IOPORT_GETIRQ('C'),2),on_latch,0);
  a->reset=on_reset;set_adc();pin('A',4,1);next_sec=1000*MS;monitor=check;
  set(500,500,3700,2900); flow_ms=20;
  if(!strncmp(family,"ee",2)){ if(rnd(2))thermal=1,Ts=90,Tc=70; tank_used=0;       /* a corrupted "no tank" setting is legal */
    run(6000);tap(P);run(12000);show("ee");for(int i=0;i<6;i++){tap(1<<rnd(6));run(2500);}set(500,500,1500,1500);thermal=0;run(5000);
    set(500,500,4050,3600);run(8000);tap(P);run(3000); }
  F("mash"){run(5000);tap(P);run(2000);for(int i=0;i<4;i++){mash(12000);if(rnd(2))level(rnd(2),rnd(2));run(1500);}level(0,1);level(1,1);run(3000);}
  F("noise"){run(5000);tap(P);run(4000);noisy(40000);run(4000);}
  F("probes"){run(5000);tap(P);run(6000);for(int i=0;i<5;i++){int w=2+rnd(2),old=adc_mv[w];adc_mv[w]=rnd(2)?0:5000;set_adc();run(3000+rnd(9000));adc_mv[w]=old;set_adc();run(2000);}
    set(500,500,3300,2500);run(3000);set(500,500,0,0);run(9000);}
  F("glitch"){ /* damp connector: up to 3 s of nonsense, steady cold boilers. Heating must go on, no alarm */
    run(5000);tap(P);set(500,500,3300,2500);run(9000);int on=0,all=0;
    for(int i=0;i<8;i++){int w=2+rnd(2);adc_mv[w]=rnd(2)?0:5000;set_adc();for(int t=300+rnd(2700);t>0;t-=50)run(50);adc_mv[2]=3300;adc_mv[3]=2500;set_adc();
      run(2500);for(int k=0;k<40;k++){run(50);on+=(relays>>4&1)|(leds>>7);all++;}
      if(strstr(lcd[1],"probe")||strstr(lcd[1],"Probe"))say("probe alarm after a short disturbance");}
    if(!(relays&0x20))say("machine switched off by a short disturbance"); if(on<all/2)say("heating did not continue after short disturbances");}
  F("clockgap"){ /* clock unreachable for 12 s across the switch-on minute */
    uint8_t q[1024];memcpy(q,ee,1024);q[1]=4;q[0x72]=7;q[0x73]=0;q[0x74]=100;q[0x75]=100;q[0x76]=0;ee_all(q);rhour=6;rmin=59;rs=45;restart();
    run(9000);rtc_fault=1+seed%3;run(12000);rtc_fault=0;run(5000);if(!(relays&0x20))say("missed the automatic on time");}
  F("strayint"){ /* noise enables an unused interrupt: the machine must carry on */
    static const int on[][2]={{0x5b,0x40},{0x5b,0x80},{0x5b,0x20},{0x5b,0xe0},{0x59,0xff},{0x2d,0xc0},{0x56,0x85},{0x26,0x8d},{0x3c,0x08},{0x2a,0xf8},{0x28,0x08},{0x57,0x80}};
    run(5000);tap(P);set(500,500,3400,2700);run(8000);int n=seed%12;avr_core_watch_write(a,on[n][0],on[n][1]);pin('D',2,1);pin('D',2,0);pin('D',3,1);pin('D',3,0);pin('B',2,1);pin('B',2,0);
    run(4000);if(!(relays&0x20))say("machine went off");tap(1);run(700);if(!(relays&8))say("no coffee any more");set(500,500,4150,3600);run(12000);
    if((relays&0x10||leds&0x80))say("heater still on 12 s after both boilers got too hot");}
  F("levels"){run(5000);tap(P);run(3000);for(int i=0;i<500;i++){level(0,rnd(2));level(1,rnd(3));run(20+rnd(150));}
    level(1,1);level(0,0);set(3700,500,3300,2600);run(50000);tap(P);level(1,0);run(15000);}
  F("clock"){rtc_fault=1+seed%4;ee[0]=0;run(6000);tap(P);run(5000);tap(1);run(2000);tap(1);run(8000);fn(P,500);run(6000);if(relays&0x20&&0)say("on");}
  F("clockon"){ /* broken clock with automatic on at 08:00: must not switch on by itself */
    uint8_t q[1024];memcpy(q,ee,1024);q[1]=4;q[0x72]=8;q[0x73]=0;q[0x74]=100;q[0x75]=100;q[0x76]=0;ee_all(q);rtc_fault=1+seed%4;rhour=8;rmin=rtc_fault==4?0:30;restart();run(20000);
    if((relays&0x20)&&rtc_fault!=4)say("broken clock switched the machine on");
    if(rtc_fault==4){tap(P);run(2000);fn(P,2000);run(3000);if(relays&0x20)say("stopped clock switched the machine on again");}}
  F("lcd"){run(5000);tap(P);run(5000);set(500,500,3400,2700);run(3000);lcd_stuck=1;run(2000);set(500,500,4100,3400);run(9000);level(1,0);run(12000);}
  F("serial"){run(5000);echo_on=0;tap(P);run(4000);for(int i=0;i<200;i++){avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT),rnd(256));if(!(i%20))keys=1<<rnd(6);else if(!(i%5))keys=0;run(rnd(60));}keys=0;run(12000);}
  F("cuts"){for(int i=0;i<9;i++){run(4000+rnd(1500));tap(P);run(rnd(3000));if(rnd(2))tap(1<<rnd(6));mash(rnd(2500));restart();}
    run(9000);if(relays&0xdc||leds&0x80)say("not in a safe state after power cuts");}
  F("keystuck"){keys=1<<(seed%6);run(6000);keys|=0;run(4000);int k=keys;for(int i=0;i<8;i++){keys=k|1<<rnd(6);run(200);keys=k;run(4000);}run(20000);keys=0;run(3000);}
  F("prebrew"){ee_poke(0x29,1);restart();run(5000);tap(P);run(7000);tap(1);run(100+seed*110);tap(1);int t0=0;for(;t0<4000&&(relays&4);t0+=10)run(10);
    char b[48];if(t0>300){sprintf(b,"pump runs on %.1f s after stop",t0/1000.);say("pump keeps running after a pre-brew stop");}run(2000);}
  F("registers"){run(5000);tap(P);set(500,500,3400,2700);run(8000);
    static const int regs[]={0x31,0x37,0x34,0x3a,0x53,0x59,0x26,0x27,0x2a,0x40,0x52,0x55,0x5b,0x41};   /* DDRx TCCR0 TIMSK ADCSRA ADMUX UCSRB UBRR TCNT0 MCUCR.. */
    int r=regs[seed%14];if(r==0x5b){avr_core_watch_write(a,r,rnd(64)<<2);} /* the chip protects bits 0-1 */
    else if(rnd(2))avr_core_watch_write(a,r,a->data[r]&~(1<<rnd(8)));else avr_core_watch_write(a,r,rnd(256));
    run(3000);set(500,500,4150,3600);run(12000);
    if((relays&0x10||leds&0x80))say("heater still on 12 s after both boilers got too hot");}
  F("nojumper"){ /* no RS232 jumper: coffee and hot water must still work (1.16 refuses, by design) */
    run(5000);echo_on=0;tap(P);run(6000);for(int i=0;i<4;i++){keys=1<<(i==2&&newpad?3:i==3?4:i);run(250);keys=0;run(150);if(!(relays&8))say("no coffee without the jumper");tap(1);run(1500);}
    tap(newpad?TEA:P);run(100);if(newpad&&!(relays&0x40))say("no hot water without the jumper");}
  F("eecopy"){ /* own settings, copy made at the first start, then the original damaged (core only) */
    uint8_t q[1024],r[1024];avr_eeprom_desc_t d={.ee=r,.offset=0,.size=1024};ee_poke(1,4);ee_poke16(0x34,937);ee_poke16(0x36,1243);ee_poke16(0x5f,187);restart();run(6000);
    d.ee=q;avr_ioctl(a,AVR_IOCTL_EEPROM_GET,&d);memcpy(r,q,1024);int f=2+rnd(0x75),l=f+rnd(0x77-f),how=rnd(4);if(how==3){f=2;l=0x76;}
    for(int i=f;i<=l;i++)if(i<0x59||i>0x5c)r[i]=how==0?0:how==1?255:rnd(256);ee_all(r);restart();run(7000);
    d.ee=r;avr_ioctl(a,AVR_IOCTL_EEPROM_GET,&d);for(int i=2;i<0x77;i++)if((i<0x59||i>0x5c)&&r[i]!=q[i]){say("own settings lost");break;}
    if(resets!=2)say("restarted by itself while repairing");tap(P);run(5000);if(!(relays&0x20))say("does not switch on after the repair");}
  F("flow"){flow_ms=seed%3==0?0:1;run(5000);tap(P);run(6000);for(int i=0;i<4;i++){tap(1<<rnd(5));run(9000);}tap(FN);run(130000);}
  printf("done %s %d resets %d lowest stack %d cycles %.0fs\n",family,seed,resets,minsp,a->cycle/11059200.);return 0;}
