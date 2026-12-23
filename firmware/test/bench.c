/* bench.c - virtual 3D5 board around a simulated ATmega32 (simavr).
 * Looks only at pins, never at firmware variables, so any firmware can run.
 * usage: bench fw.bin old|new scenario seed out.log [eeprom_in]             */
#include <simavr/sim_avr.h>
#include <simavr/avr_adc.h>
#include <simavr/avr_eeprom.h>
#include <simavr/avr_ioport.h>
#include <simavr/avr_uart.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#define MS 11059ULL
static avr_t *a; static FILE *out;
static int getenv_dbg,newpad,is116,unported;
/* inputs */
static int keys, flow_ms, echo_on = 1, lcd_stuck; static int adc_mv[4] = {500,500,3700,2900};
/* outputs */
static uint8_t relays, leds; static uint32_t shift;
/* clock chip */
static uint8_t nv[64]; static int rs=0, rmin=0, rhour=9, rday=3; static uint64_t next_sec;
static int thermal; static double Tc=20, Ts=20; /* boiler model */

#define REG(x) a->data[x]
#define PINB_ 0x36
#define DDRB_ 0x37
#define PORTB_ 0x38
#define PINA_ 0x39
#define DDRA_ 0x3a
#define PORTA_ 0x3b
#define PORTC_ 0x35
#define DDRD_ 0x31
#define PORTD_ 0x32
static void pin(char p,int b,int v){avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_IOPORT_GETIRQ(p),b),v);}
static void set_adc(void){for(int i=0;i<4;i++)avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_ADC_GETIRQ,i),adc_mv[i]);}
static uint8_t bcd(int v){return (v/10)<<4|v%10;}
static int rtc_fault;
static uint8_t rtc_get(int r){if(rtc_fault==3)return rand();switch(r){case 0:return bcd(rs);case 1:return bcd(rmin);case 2:return bcd(rhour);case 3:return rday;case 4:return 0x15;case 5:return 0x06;case 6:return 0x24;default:return nv[r&63];}}
static void rtc_put(int r,uint8_t v){int d=(v>>4)*10+(v&15);switch(r){case 0:rs=((v&0x7f)>>4)*10+(v&15);break;case 1:rmin=d;break;case 2:rhour=((v&0x3f)>>4)*10+(v&15);break;case 3:rday=v&7;break;default:nv[r&63]=v;}}
/* I2C slave */
static int i_scl=1,i_sda=1,i_state,i_bit,i_byte,i_reg,i_read,i_first,i_drive=1;
static int rtc_fault;            /* 1 chip absent, 2 data line stuck low, 3 random data, 4 stopped */
static void i2c_poll(void){
  if(rtc_fault==1||rtc_fault==2){int v=rtc_fault==1;if(((REG(PINA_)>>4)&1)!=v&&!((REG(DDRA_)>>4)&1)){pin('A',4,!v);pin('A',4,v);}return;}
  int scl=(REG(PORTD_)>>7)&1, m=(REG(DDRA_)>>4)&1?(REG(PORTA_)>>4)&1:1, sda=m&i_drive;
  /* newer simavr recalculates a pin when the firmware changes DDR or PORT: hold our level */
  if(!((REG(DDRA_)>>4)&1)&&((REG(PINA_)>>4)&1)!=i_drive){pin('A',4,!i_drive);pin('A',4,i_drive);}
  if(scl==i_scl&&sda==i_sda)return;
  if(scl&&i_scl&&sda!=i_sda){ if(!sda){i_state=1;i_bit=0;i_byte=0;i_read=0;i_drive=1;}else{i_state=0;i_drive=1;} }
  else if(scl&&!i_scl){ /* rising: sample */
    if(i_state==1&&i_bit<8){i_byte=i_byte<<1|sda;i_bit++;}
    else if(i_state==1&&i_bit==8)i_bit=9;
    else if(i_state==2){ if(i_bit<8)i_bit++; else {i_first=sda;i_bit=9;} } }
  else if(!scl&&i_scl){ /* falling: change */
    if(i_state==1){ if(i_bit==8)i_drive=0;
      else if(i_bit==9){ i_drive=1;
        if(!i_read){ if((i_byte&0xFE)!=0xD0){i_state=0;} else if(i_byte&1){i_state=2;i_drive=(rtc_get(i_reg)>>7)&1;i_bit=0;i_scl=scl;i_sda=m&i_drive;pin('A',4,i_drive);return;} else i_read=1; }
        else if(i_read==1){i_reg=i_byte&63;i_read=2;} else {rtc_put(i_reg,i_byte);i_reg=(i_reg+1)&63;}
        i_bit=0;i_byte=0; } }
    else if(i_state==2){ if(i_bit<8)i_drive=(rtc_get(i_reg)>>(7-i_bit))&1; else if(i_bit==8)i_drive=1;
      else { i_reg=(i_reg+1)&63; if(i_first){i_state=0;i_drive=1;} else {i_bit=0;i_drive=(rtc_get(i_reg)>>7)&1;} } } }
  i_scl=scl;i_sda=m&i_drive;pin('A',4,i_drive);
}
static int keybits(void){ return keys; }
static void portb_poll(void){ static int last=-1,ld=-1; int v, now=REG(DDRB_)|REG(PORTB_)<<8; if(now!=ld){ld=now;last=-1;}
  if(!(REG(PORTD_)&0x08)) v = (REG(PORTC_)&0x08)?0xff:(uint8_t)~keybits();
  else v = lcd_stuck?0xff:0x00;
  if(REG(DDRB_)==0&&REG(PINB_)!=v){int w=REG(PINB_)^v;for(int i=0;i<8;i++)if(w>>i&1){pin('B',i,!(v>>i&1));pin('B',i,v>>i&1);}last=v;}
  if(v!=last){for(int i=0;i<8;i++)if(((v^last)>>i)&1||last<0)pin('B',i,(v>>i)&1);last=v;} }
static char lcd[2][17]={"                ","                "};static int la;
static void lcd_poll(void){static uint8_t p;uint8_t v=REG(PORTA_);if((p&0x20)&&!(v&0x20)&&!(v&0x40)&&REG(DDRB_)==0xff){uint8_t d=REG(PORTB_);
 if(v&0x80){int c=la&0x3f;if(c<16)lcd[la>>6&1][c]=d>=32&&d<127?d:'?';la++;}else if(d&0x80)la=d&0x7f;}p=v;}
static void show(const char*n){printf("%-26s |%s|  |%s|\n",n,lcd[0],lcd[1]);}
static void sr_poll(void){lcd_poll(); static uint8_t p; uint8_t c=REG(PORTC_),r=c&~p; if(c==p)return;
  if(r&2)shift=shift<<1|(c&1); if(r&4){relays=(shift>>8)&0xff;leds=shift&0xff;} p=c; }
static void echo(struct avr_irq_t*i,uint32_t v,void*x){if(echo_on)avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT),v);}
/* probe voltage for a temperature, inverse of the table (0.2 C per count from 10.6 C) */
static int mv_for(double t){double n=108+(t-0.6)*(860-108)/(147.4-0.6);if(n<40)n=40;return (int)(n*5000/1023+0.5);}
static uint64_t t_next_sample, t_flow, t_phys;
static void (*monitor)(void);    /* called every 10 ms, for stress.c */
static void run(double ms){ static int lk=-1,la[4]; if(getenv("KEYLOG")&&(keys!=lk||memcmp(la,adc_mv,sizeof la))&&!thermal){printf("%.2f keys=%02x adc=%d,%d,%d,%d\n",a->cycle/11059200.,keys,adc_mv[0],adc_mv[1],adc_mv[2],adc_mv[3]);lk=keys;memcpy(la,adc_mv,sizeof la);} uint64_t e=a->cycle+(uint64_t)(ms*MS);
  while(a->cycle<e){
    sr_poll();portb_poll();i2c_poll();
    if(a->cycle>=t_next_sample){t_next_sample+=10*MS;fputc(relays,out);fputc(leds,out);if(monitor)monitor();}
    if(flow_ms&&(relays&0x0C)==0x0C&&a->cycle>=t_flow){static int x;x^=1;pin('D',6,x);t_flow=a->cycle+flow_ms*MS/2;}
    if(a->cycle>=next_sec){next_sec+=1000*MS;if(rtc_fault!=4&&++rs>59){rs=0;if(++rmin>59){rmin=0;if(++rhour>23){rhour=0;rday=rday%7+1;}}}}
    if(thermal&&a->cycle>=t_phys){t_phys+=100*MS; /* 1.0 kW/1.5 L coffee, 2.0 kW/3.5 L steam: warm-up sped up */
      Tc+=((leds&0x80)?0.045:0)-(Tc-20)*0.00006; Ts+=((relays&0x10)?0.055:0)-(Ts-20)*0.00006;
      adc_mv[3]=mv_for(Tc);adc_mv[2]=mv_for(Ts);set_adc();}
    if(is116&&!unported&&REG(0x31a)>3){unported=1;printf("UNPORTED %ld\n",(long)(a->cycle/(10*MS)));}
    if(is116&&getenv_dbg){static int l=-1;int h=REG(0x318)|REG(0x2bc)<<4|REG(0x319)<<8|REG(0x31a)<<12|REG(0x31b)<<16;if(h!=l){printf("%.2f   [1.16 state=%d brew=%d tea=%d menu=%d/%d fn=%d armed=%d]\n",a->cycle/11059200.,REG(0x318),REG(0x2bc),REG(0x319),REG(0x31a),REG(0x31b),REG(0x2bb),REG(0x3e0));l=h;}}
    int s=avr_run(a); if(s==cpu_Done||s==cpu_Crashed){printf("CPU STOPPED pc=%x\n",a->pc);exit(1);} } }
#define P (newpad?4:32)      /* power key */
#define S (newpad?32:4)      /* steam temperature key */
#define FN 16
#define TEA 32
static void tap(int k){keys=k;run(250);keys=0;run(250);}
static void fn(int k,double after){keys=FN;run(250);keys=FN|k;run(250);keys=FN;run(150);keys=0;run(after);}
static void set(int l,int t,int s,int c){adc_mv[0]=l;adc_mv[1]=t;adc_mv[2]=s;adc_mv[3]=c;set_adc();}
static void on(void){tap(P);run(5000);}
static void reboot(void){avr_reset(a);set_adc();run(5000);}
static int rnd(int n){return rand()%n;}
static void ee_poke(int adr,int v){uint8_t b=v;avr_eeprom_desc_t d={.ee=&b,.offset=adr,.size=1};avr_ioctl(a,AVR_IOCTL_EEPROM_SET,&d);}
static void ee_poke16(int adr,int v){ee_poke(adr,v&255);ee_poke(adr+1,v>>8);}

static void scenario(const char*n){
#define SC(x) else if(!strcmp(n,x))
  if(0){}
  SC("screens"){ee_poke(0x4a,1);reboot();show("standby");run(1700);on();show("on");set(500,500,3700,2700);run(3000);show("coffee cold, heating");flow_ms=30;tap(FN);run(3000);show("shot");tap(FN);run(800);tap(TEA);run(1500);show("hot water");tap(TEA);fn(2,300);show("FN+2");tap(2);show("  key 2 = up");tap(FN);run(300);fn(S,300);show("FN+steam key");tap(FN);run(300);fn(8,300);show("FN+4");tap(2);tap(FN);show("  on, then FN");tap(FN);for(int q=0;q<3;q++)tap(FN);show("  4x FN");for(int q=0;q<4;q++)tap(FN);run(300);set(500,4000,3700,2900);run(8000);show("tank empty A");run(1600);show("tank empty B");}
  SC("blank"){for(int q=0;q<1024;q++)ee_poke(q,255);reboot();on();set(500,500,3700,2900);run(5000);set(500,500,4000,2900);run(12000);printf("steam at 139 C: steam heater %s\n",relays&16?"ON":"off");show("blank EEPROM");}
  SC("adcrate"){on();run(3000);/*ADCRATE*/uint64_t e=a->cycle+20000*MS;long n=0,k=0;int p=REG(0x27),pk=REG(PORTD_)&8;while(a->cycle<e){sr_poll();portb_poll();i2c_poll();avr_run(a);if((REG(0x27)&3)!=(p&3)){n++;p=REG(0x27);}int q=REG(PORTD_)&8;if(q!=pk){k++;pk=q;}}printf("all four inputs every %.2f ms, keys every %.2f ms\n",20000./(n/4.),20000./(k/2.));}
  SC("preset"){run(100);keys=1|4|16;run(5500);keys=0;run(1500);reboot();}
  SC("onoff"){on();run(3000);fn(P,3000);on();fn(P,2000);}
  SC("doses"){flow_ms=20;on();for(int k=1;k<=4;k++){tap(1<<(k-1));run(8000);}tap(FN);run(6000);tap(2);run(2000);tap(1);run(1000);tap(8);run(2000);}
  SC("tea"){on();tap(TEA);run(14000);tap(TEA);run(3000);tap(TEA);run(2000);}
  SC("teapump"){ee_poke(0x28,1);reboot();on();tap(TEA);run(3000);tap(TEA);run(1000);flow_ms=20;tap(1);run(500);tap(TEA);run(14000);}
  SC("prebrew"){ee_poke(0x29,1);reboot();flow_ms=20;on();tap(1);run(8000);tap(2);run(10000);if(newpad)tap(4);else tap(4);run(6000);tap(1);run(1000);tap(1);run(2000);}
  SC("clean"){on();fn(1,152000);}
  SC("cleanstop"){on();fn(1,12000);tap(8);run(3000);}
  SC("noflow"){on();tap(2);run(125000);}
  SC("fill"){on();set(4000,500,3700,2900);run(9000);set(500,500,3700,2900);run(5000);set(4000,500,3400,2700);run(45000);set(500,500,3400,2700);run(6000);}
  SC("filltimeout"){on();set(4000,500,3600,2900);run(130000);tap(1);run(1500);fn(P,1000);set(500,500,3600,2900);on();run(3000);}
  SC("fillshot"){flow_ms=60;on();tap(FN);run(2000);set(4000,500,3700,2900);run(5000);tap(FN);run(8000);set(500,500,3700,2900);run(5000);}
  SC("tank"){on();set(500,4000,3500,2700);run(9000);tap(1);run(1000);set(500,500,3500,2700);run(6000);flow_ms=80;tap(FN);run(1000);set(500,4000,3500,2700);run(8000);tap(1);run(3000);set(500,500,3500,2700);run(6000);}
  SC("tank_absent"){ee_poke(0x4f,0);reboot();on();set(500,4000,3500,2700);run(9000);tap(TEA);run(3000);}
  SC("sens"){for(int z=0;z<3;z++){ee_poke(2,z);reboot();if(z==0)on();for(int v=1000;v<=2600;v+=100){set(v,500,3700,2900);run(3500);}set(500,500,3700,2900);run(4000);}}
  SC("probes"){on();set(500,500,3500,2700);run(4000);set(500,500,50,2700);run(8000);set(500,500,3500,2700);run(4000);set(500,500,4900,2700);run(8000);set(500,500,3500,4900);run(8000);set(500,500,3500,50);run(8000);set(500,500,3500,2700);run(5000);}
  SC("heat"){on();for(int t=600;t<=960;t+=8){int c=mv_for(t/10.);set(500,500,mv_for(t/10.+25),c);run(2200);}}
  SC("heatfull"){ee_poke(0x48,0);reboot();on();for(int t=850;t<=940;t+=4){set(500,500,mv_for(t/10.+28),mv_for(t/10.));run(4000);}}
  SC("thermostat"){for(int q=0x38;q<0x44;q++)ee_poke(q,0);reboot();on();for(int t=900;t<=940;t+=4){set(500,500,mv_for(t/10.+28),mv_for(t/10.));run(4500);}for(int t=940;t>=900;t-=4){set(500,500,mv_for(t/10.+28),mv_for(t/10.));run(4500);}}
  SC("gains"){ee_poke16(0x38,30);ee_poke16(0x3a,60);ee_poke16(0x3c,7);ee_poke16(0x3e,5);ee_poke16(0x40,20);ee_poke16(0x42,150);reboot();on();for(int t=860;t<=930;t+=4){set(500,500,mv_for(t/10.+28),mv_for(t/10.));run(4000);}}
  SC("fahrenheit"){ee_poke(0x33,1);ee_poke16(0x34,1976);ee_poke16(0x36,2480);ee_poke16(0x44,90);reboot();on();for(int t=860;t<=930;t+=5){set(500,500,mv_for(t/10.+28),mv_for(t/10.));run(4000);}}
  SC("warmup"){thermal=1;Tc=20+rnd(300)/100.;Ts=20+rnd(300)/100.;run(100);on();run(420000);}
  SC("steamtemp"){on();fn(S,300);for(int q=0;q<4;q++)tap(2);tap(1);tap(FN);run(1500);set(500,500,mv_for(120.3),2900);run(8000);set(500,500,mv_for(121.5),2900);run(8000);}
  SC("steamlimits"){on();fn(S,300);keys=2;run(9000);keys=0;run(300);keys=1;run(6000);keys=0;run(300);tap(4);run(300);tap(FN);run(1000);}
  SC("coffeetemp"){on();fn(2,300);keys=1;run(4000);keys=0;run(200);tap(FN);run(1500);set(500,500,3700,mv_for(88));run(6000);}
  SC("edittimeout"){on();fn(2,300);tap(2);run(62000);tap(TEA);run(2000);tap(TEA);run(500);}
  SC("prebrewmenu"){flow_ms=20;on();fn(8,300);tap(2);tap(FN);tap(2);tap(2);tap(FN);tap(1);tap(FN);for(int q=0;q<6;q++)tap(FN);run(1500);tap(1);run(7000);}
  SC("teach"){flow_ms=20;on();keys=FN;run(6200);keys=0;run(500);tap(1);run(2000);tap(1);run(1000);tap(TEA);run(4000);tap(TEA);run(1000);tap(8);run(3000);tap(8);run(1000);run(40000);tap(1);run(4000);tap(TEA);run(7000);}
  SC("teachlong"){flow_ms=100;on();keys=FN;run(6200);keys=0;run(500);tap(2);run(65000);tap(1);run(3000);}
  SC("powercut_on"){on();run(2000);reboot();run(3000);}
  SC("powercut_shot"){flow_ms=30;on();tap(FN);run(3000);reboot();run(3000);}
  SC("powercut_off"){on();fn(P,2000);reboot();run(2000);}
  SC("noecho"){flow_ms=20;on();echo_on=0;tap(1);run(1500);tap(TEA);run(1500);echo_on=1;tap(1);run(4000);}
  SC("autoonoff"){rhour=6;rmin=58;rs=40;ee_poke(0x72,7);ee_poke(0x73,0);ee_poke(0x74,7);ee_poke(0x75,2);reboot();run(230000);}
  SC("closedday"){rday=4;rhour=6;rmin=59;rs=30;ee_poke(0x72,7);ee_poke(0x73,0);ee_poke(0x76,4);reboot();run(60000);}
  SC("filteralarm"){flow_ms=10;ee_poke(0x32,1);ee_poke(0x59,98);reboot();on();for(int q=0;q<3;q++){tap(1);run(2500);}reboot();run(1000);avr_reset(a);set_adc();keys=1|2;run(5000);keys=0;run(2000);}
  SC("service"){flow_ms=4;ee_poke16(0x46,1);reboot();on();tap(FN);run(9000);tap(FN);run(9000);tap(FN);run(9000);run(2000);avr_reset(a);set_adc();keys=4|8;run(5000);keys=0;run(2000);}
  SC("corrupt"){ee_poke(2,9);ee_poke16(0x5d,5000);ee_poke(0x72,77);on();reboot();run(3000);on();run(2000);}
  SC("lcdstuck"){on();set(500,500,3500,2900);run(5000);lcd_stuck=1;run(3000);set(500,500,4100,2900);run(20000);}
  SC("fuzz"){flow_ms=5+rnd(60);if(rnd(3)==0)ee_poke(0x29,1);if(rnd(3)==0)ee_poke(0x28,1);if(rnd(3)==0)ee_poke(0x48,0);reboot();on();
    for(int q=0;q<45;q++){int r=rnd(20);
      if(r<9)tap(1<<rnd(6)); else if(r<11)fn(1<<rnd(4),200); else if(r==11)fn(P,300);
      else if(r==12){tap(P);} else if(r==13)set(rnd(2)?500:4000,adc_mv[1],adc_mv[2],adc_mv[3]);
      else if(r==14)set(adc_mv[0],rnd(3)?500:4000,adc_mv[2],adc_mv[3]);
      else if(r==15)set(adc_mv[0],adc_mv[1],3300+rnd(500),2600+rnd(350));
      else if(r==16){keys=(1<<rnd(6))|(1<<rnd(6));if(keys&16)keys=rnd(16);run(300);keys=0;run(200);} else run(rnd(4000));
      run(100+rnd(900));}
    set(500,500,3700,2900);run(3000);}
  else {printf("unknown scenario %s\n",n);exit(2);}
}
int main(int c,char**v){
  static uint8_t f[32768],ee[1024];memset(f,255,sizeof f);memset(ee,255,sizeof ee);
  getenv_dbg=getenv("KEYLOG")!=0;newpad=!strcmp(v[2],"new");is116=strstr(v[1],"v116")!=0;srand(atoi(v[4]));
  FILE*p=fopen(v[1],"rb");if(!p||!fread(f,1,sizeof f,p))return 3;fclose(p);
  if(c>6){p=fopen(v[6],"rb");if(!p||fread(ee,1,1024,p)!=1024)return 3;fclose(p);}
  out=fopen(v[5],"wb");
  a=avr_make_mcu_by_name("atmega32");avr_init(a);a->frequency=11059200;a->vcc=a->avcc=a->aref=5000;a->log=0;
  avr_loadcode(a,f,sizeof f,0);a->codeend=32767;
  avr_eeprom_desc_t d={.ee=ee,.offset=0,.size=1024};avr_ioctl(a,AVR_IOCTL_EEPROM_SET,&d);
  uint32_t fl=0;avr_ioctl(a,AVR_IOCTL_UART_SET_FLAGS('0'),&fl);
  avr_irq_register_notify(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_OUTPUT),echo,0);
  set_adc();pin('A',4,1);t_phys=t_next_sample=0;next_sec=1000*MS;
  if(strcmp(v[3],"preset"))run(5000);
  scenario(v[3]);fclose(out);
  char q[512];snprintf(q,sizeof q,"%s.ee",v[5]);p=fopen(q,"wb");
  avr_eeprom_desc_t g={.ee=NULL,.offset=0,.size=1024};avr_ioctl(a,AVR_IOCTL_EEPROM_GET,&g);fwrite(g.ee,1,1024,p);fclose(p);
  if(thermal)printf("final coffee %.2f steam %.2f\n",Tc,Ts);
  return 0;}
