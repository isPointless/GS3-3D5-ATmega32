/* bench.c - virtual 3D5 board around a simulated ATmega32 (simavr).
 * Looks only at pins, never at firmware variables, so any firmware can run.
 * usage: bench fw.bin old|new scenario seed out.log [eeprom_in]
 * Build: ./build.sh (fetches simavr). License: GPL-3.0, see LICENSE.
 * Scenarios survey, alarms2 and detail print every new screen; link, limits
 * and lib put a pretend IoT module on CN8 (docs/link-protocol.md), the last
 * one through the module's own library, iot-module/lib/gs3link.             */
#include "gs3link.h"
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
static uint8_t lcd[2][16]; static int la, cgmode, cga; static uint8_t cg[64], cg_shown[64];
static void lcd_poll(void){static uint8_t p;uint8_t v=REG(PORTA_);if((p&0x20)&&!(v&0x20)&&!(v&0x40)&&REG(DDRB_)==0xff){uint8_t d=REG(PORTB_);
 if(v&0x80){ if(cgmode){cg[cga&63]=d&31;cga++;} else {int c=la&0x3f;if(c<16)lcd[la>>6&1][c]=d;la++;} }
 else if(d&0x80){la=d&0x7f;cgmode=0;} else if(d&0x40){cga=d&0x3f;cgmode=1;}
 else if(d==1){memset(lcd,' ',sizeof lcd);la=0;cgmode=0;} else if((d&0xFE)==2){la=0;cgmode=0;} }p=v;}
static const char*glyph(uint8_t b,char*buf){static const char*c[8]={"\xe2\x91\xa0","\xe2\x91\xa1","\xe2\x91\xa2","\xe2\x91\xa3","\xe2\x91\xa4","\xe2\x91\xa5","\xe2\x91\xa6","\xe2\x91\xa7"};
 if(b<16)return c[b&7]; if(b>=32&&b<127){buf[0]=b;buf[1]=0;return buf;} if(b==0xDF)return "\xc2\xb0"; if(b==0xFF)return "\xe2\x96\x88"; if(b==0xDB)return "\xe2\x96\xa1";
 snprintf(buf,8,"{%02X}",b);return buf;}
static void render(int line,char*o){o[0]=0;char b[8];for(int i=0;i<16;i++)strcat(o,glyph(lcd[line][i],b));}
static void show(const char*n){char x[128],y[128];render(0,x);render(1,y);printf("%9.2fs  %-30s |%s|  |%s|\n",a->cycle/11059200.,n,x,y);}
static char lbl_buf[64]="boot"; static void scr_check(void);static void show(const char*n);
static void L(const char*s){if(a){char x[96];snprintf(x,sizeof x,"   end of: %s",lbl_buf);show(x);}snprintf(lbl_buf,sizeof lbl_buf,"%s",s);}
static uint8_t seen[3000][32]; static int nseen; static uint64_t t_scr; static int allc; static uint8_t lastraw[32];
static void scr_check(void){
  if(memcmp(cg,cg_shown,64)){ for(int k=0;k<8;k++) if(memcmp(cg+8*k,cg_shown+8*k,8)){
      char b[8]; printf("%9.2fs  GLYPH %s defined:", a->cycle/11059200., glyph(k,b));
      for(int r=0;r<8;r++){printf(" ");for(int c=4;c>=0;c--)putchar(cg[8*k+r]>>c&1?'#':'.');} printf("\n"); }
    memcpy(cg_shown,cg,64); }
  uint8_t t[32]; for(int i=0;i<32;i++){uint8_t b=lcd[i/16][i%16]; t[i]=(b>='0'&&b<='9')?'#':b;}
  static uint8_t prev[32]; static uint8_t prevraw[32]; if(memcmp(prev,t,32)||memcmp(prevraw,lcd,32)){memcpy(prev,t,32);memcpy(prevraw,lcd,32);return;}
  if(allc){ if(memcmp(lastraw,lcd,32)){memcpy(lastraw,lcd,32);char x[128],y[128];render(0,x);render(1,y);printf("%9.2fs  %-30s |%s|  |%s|\n", a->cycle/11059200., lbl_buf, x, y);} return; }
  for(int i=0;i<nseen;i++) if(!memcmp(seen[i],t,32)) return;
  if(nseen<3000) memcpy(seen[nseen++],t,32);
  char x[128],y[128];render(0,x);render(1,y);
  printf("%9.2fs  %-30s |%s|  |%s|\n", a->cycle/11059200., lbl_buf, x, y);
}
static void sr_poll(void){lcd_poll(); static uint8_t p; uint8_t c=REG(PORTC_),r=c&~p; if(c==p)return;
  if(r&2)shift=shift<<1|(c&1); if(r&4){relays=(shift>>8)&0xff;leds=shift&0xff;} p=c; }

/* ---- a pretend IoT module on CN8 (docs/link-protocol.md) ---- */
static int module, screens; /* listen as a module / print screens: off for compare.py and stress */
static int mod_on, mod_scale, mod_weight, mod_gpp, mod_print = 1; static uint64_t t_mod;
static int n_frames[256], n_bad; static uint8_t last_status[64]; static int frames_total;
static uint16_t crc16(const uint8_t *d, int n){uint16_t c=0xFFFF;for(int i=0;i<n;i++){c^=d[i];for(int k=0;k<8;k++)c=c&1?(c>>1)^0x8408:c>>1;}return c;}
static void mod_send(int type,const uint8_t*p,int n){static uint8_t seq;uint8_t f[64];f[0]=0xA5;f[1]=n;f[2]=type;f[3]=seq++;memcpy(f+4,p,n);uint16_t c=crc16(f+1,n+3);f[4+n]=c;f[5+n]=c>>8;
  for(int i=0;i<n+6;i++)avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT),f[i]);}
#define U16(p) ((p)[0]|(p)[1]<<8)
static double now_s(void){return a->cycle/11059200.;}
static long ack_count[8];
static void decode(const uint8_t*f){int n=f[1],t=f[2];const uint8_t*p=f+4;n_frames[t]++;frames_total++;if(t==4)ack_count[p[2]&7]++;
  if(t==2){memcpy(last_status,p,n);}
  if(!mod_print)return;
  if(t==1)printf("%9.2fs  <- HELLO protocol %d, firmware %d.%d, power key %d, features %d\n",now_s(),p[0],p[1],p[2],p[3],p[4]);
  else if(t==3)printf("%9.2fs  <- EVENT %d arg %d value %d value2 %d\n",now_s(),p[2],p[3],U16(p+4),U16(p+6));
  else if(t==4)printf("%9.2fs  <- ACK seq %d type 0x%02X result %d reason %d\n",now_s(),p[0],p[1],p[2],p[3]);
  else if(t==5){printf("%9.2fs  <- VALUES",now_s());for(int i=0;i+2<n;i+=3)printf(" %d=%d",p[i],U16(p+i+1));printf("\n");}
  else if(t==6)printf("%9.2fs  <- COUNTERS total %u keys %d %d %d %d FN %d tea %d service %u litres %d\n",now_s(),p[0]|p[1]<<8|p[2]<<16|p[3]<<24,U16(p+4),U16(p+6),U16(p+8),U16(p+10),U16(p+12),U16(p+14),p[16]|p[17]<<8|p[18]<<16|p[19]<<24,U16(p+20));
  else if(t==7)printf("%9.2fs  <- RAW levels %d %d probes %d %d -> %.1f %.1f C, pulses %d, keys %02X relays %02X leds %02X clock %02X %02X %02X, restart %02X state %02X lock %02X, loop %d ms, stack free %d\n",
     now_s(),U16(p+2),U16(p+4),U16(p+6),U16(p+8),U16(p+10)/10.,U16(p+12)/10.,U16(p+14),p[16],p[17],p[18],p[21],p[20],p[19],p[26],p[27],p[28],U16(p+29),U16(p+31));
  else if(t==8){printf("%9.2fs  <- MEMORY 0x%03X:",now_s(),U16(p));for(int i=2;i<n;i++)printf(" %02X",p[i]);printf("\n");}
}
static void show_status(const char*why){const uint8_t*p=last_status;
  printf("%9.2fs     STATUS (%s): state %d flags %02X phase %d b5 %02X coffee %.1f steam %.1f set %.1f/%.1f pid %d%%/%d%% out %02X lights %02X alarms %04X shot %ds %dp stop-at %d cup %.1fg target %.1fg warmup %d clock %02d:%02d d%d events %d errors %d last-end %d text %d\n",
   now_s(),why,p[2],p[3],p[4],p[5],U16(p+6)/10.,U16(p+8)/10.,U16(p+10)/10.,U16(p+12)/10.,p[14],p[15],p[16],p[17],U16(p+18),p[20],U16(p+21),p[23],(int16_t)U16(p+24)/10.,U16(p+26)/10.,U16(p+28),p[30],p[31],p[32],p[33],p[34],p[35],p[36]);}
static void mod_byte(uint8_t b){static uint8_t f[64];static int k;
  if(k==0&&b!=0xA5)return; if(k==1&&b>48){k=0;n_bad++;return;} f[k++]=b; if(k<6||k<f[1]+6)return; k=0;
  uint16_t c=crc16(f+1,f[1]+3); if((f[f[1]+4]|f[f[1]+5]<<8)!=c){n_bad++;return;} decode(f);}
/* the library as the module: parse everything the machine sends */
static gs3_parser lib_p; static gs3_status lib_st; static int lib_frames, lib_status, lib_values; static uint16_t lib_vals[64]; static int lib_ack_result=-1, lib_ack_reason;
static void raw_send(const uint8_t*f,size_t n){for(size_t i=0;i<n;i++)avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT),f[i]);}
static void lib_byte(uint8_t b){gs3_frame f; if(!gs3_parser_feed(&lib_p,b,&f))return; lib_frames++;
  gs3_event e; gs3_ack k; gs3_hello h;
  if(gs3_decode_status(&f,&lib_st))lib_status++;
  else if(gs3_decode_event(&f,&e))printf("%9.2fs  lib EVENT %d arg %d value %d value2 %d\n",now_s(),e.code,e.arg,e.value,e.value2);
  else if(gs3_decode_ack(&f,&k)){lib_ack_result=k.result;lib_ack_reason=k.reason;printf("%9.2fs  lib ACK type 0x%02X result %d reason %d\n",now_s(),k.type,k.result,k.reason);}
  else if(gs3_decode_hello(&f,&h))printf("%9.2fs  lib HELLO protocol %d firmware %d.%d power key %d\n",now_s(),h.protocol,h.major,h.minor,h.power_key);
  else if(f.type==GS3_VALUES){uint8_t id[16];uint16_t v[16];int m=gs3_decode_values(&f,id,v,16);for(int i=0;i<m;i++){lib_vals[id[i]]=v[i];lib_values++;}}
}
static void lib_status_print(const char*why){gs3_status*t=&lib_st;printf("%9.2fs  lib STATUS (%s): state %d coffee %.1f steam %.1f phase %d out %02X shot %ds %dp cup %.1fg target %.1fg clock %02d:%02d d%d last-end %d\n",
  now_s(),why,t->state,t->coffee/10.,t->steam/10.,t->phase,t->outputs,t->shot_seconds,t->shot_pulses,t->cup/10.,t->target/10.,t->hour,t->minute,t->weekday,t->last_end);}
static void echo(struct avr_irq_t*i,uint32_t v,void*x){if(module){mod_byte(v);lib_byte(v);}if(echo_on)avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT),v);}
/* probe voltage for a temperature, inverse of the table (0.2 C per count from 10.6 C) */
static int mv_for(double t){double n=108+(t-0.6)*(860-108)/(147.4-0.6);if(n<40)n=40;return (int)(n*5000/1023+0.5);}
static uint64_t t_next_sample, t_flow, t_phys; static int sp_min=0xFFFF;
static void (*monitor)(void);    /* called every 10 ms, for stress.c */
static void run(double ms){ static int lk=-1,la[4]; if(getenv("KEYLOG")&&(keys!=lk||memcmp(la,adc_mv,sizeof la))&&!thermal){printf("%.2f keys=%02x adc=%d,%d,%d,%d\n",a->cycle/11059200.,keys,adc_mv[0],adc_mv[1],adc_mv[2],adc_mv[3]);lk=keys;memcpy(la,adc_mv,sizeof la);} uint64_t e=a->cycle+(uint64_t)(ms*MS);
  while(a->cycle<e){
    sr_poll();portb_poll();i2c_poll();
    if(t_scr>a->cycle+100*MS)t_scr=a->cycle; if(next_sec>a->cycle+2000*MS)next_sec=a->cycle+1000*MS;
    if(screens&&a->cycle>=t_scr){t_scr+=20*MS;scr_check();}
    if(a->cycle>=t_next_sample){t_next_sample+=10*MS;fputc(relays,out);fputc(leds,out);if(monitor)monitor();}
    if(flow_ms&&(relays&0x0C)==0x0C&&a->cycle>=t_flow){static int x;x^=1;pin('D',6,x);if(x)mod_weight+=mod_gpp;t_flow=a->cycle+flow_ms*MS/2;}
    if(mod_on&&a->cycle>=t_mod){t_mod=a->cycle+100*MS;static uint8_t sq;uint8_t f[GS3_MAX_FRAME];raw_send(f,gs3_encode_module(f,sq++,mod_scale,0,mod_weight));}
    if(a->cycle>=next_sec){next_sec+=1000*MS;if(rtc_fault!=4&&++rs>59){rs=0;if(++rmin>59){rmin=0;if(++rhour>23){rhour=0;rday=rday%7+1;}}}}
    if(thermal&&a->cycle>=t_phys){t_phys+=100*MS; /* 1.0 kW/1.5 L coffee, 2.0 kW/3.5 L steam: warm-up sped up */
      Tc+=((leds&0x80)?0.045:0)-(Tc-20)*0.00006; Ts+=((relays&0x10)?0.055:0)-(Ts-20)*0.00006;
      adc_mv[3]=mv_for(Tc);adc_mv[2]=mv_for(Ts);set_adc();}
    if(is116&&!unported&&REG(0x31a)>3){unported=1;printf("UNPORTED %ld\n",(long)(a->cycle/(10*MS)));}
    if(is116&&getenv_dbg){static int l=-1;int h=REG(0x318)|REG(0x2bc)<<4|REG(0x319)<<8|REG(0x31a)<<12|REG(0x31b)<<16;if(h!=l){printf("%.2f   [1.16 state=%d brew=%d tea=%d menu=%d/%d fn=%d armed=%d]\n",a->cycle/11059200.,REG(0x318),REG(0x2bc),REG(0x319),REG(0x31a),REG(0x31b),REG(0x2bb),REG(0x3e0));l=h;}}
    {int sp=a->data[0x5D]|a->data[0x5E]<<8; if(sp>0x100&&sp<sp_min)sp_min=sp;}
    int s=avr_run(a); if(s==cpu_Done||s==cpu_Crashed){printf("CPU STOPPED pc=%x\n",a->pc);exit(1);} } }
#define P (newpad?4:32)      /* power key */
#define S (newpad?32:4)      /* steam temperature key */
#define FN 16
#define TEA 32
static void tap(int k){keys=k;run(250);keys=0;run(250);}
static void fn(int k,double after){keys=FN;run(250);keys=FN|k;run(250);keys=FN;run(150);keys=0;run(after);}
static void set(int l,int t,int s,int c){adc_mv[0]=l;adc_mv[1]=t;adc_mv[2]=s;adc_mv[3]=c;set_adc();}
static void on(void){tap(P);run(5000);}
static void reboot(void){avr_reset(a);next_sec=a->cycle+1000*MS;set_adc();run(5000);}
static int rnd(int n){return rand()%n;}
static void ee_poke(int adr,int v){uint8_t b=v;avr_eeprom_desc_t d={.ee=&b,.offset=adr,.size=1};avr_ioctl(a,AVR_IOCTL_EEPROM_SET,&d);}
static void ee_poke16(int adr,int v){ee_poke(adr,v&255);ee_poke(adr+1,v>>8);}
static uint8_t ee_saved[1024];
static void ee_save(void){avr_eeprom_desc_t g={.ee=NULL,.offset=0,.size=1024};avr_ioctl(a,AVR_IOCTL_EEPROM_GET,&g);memcpy(ee_saved,g.ee,1024);}
static void ee_restore(void){avr_eeprom_desc_t d={.ee=ee_saved,.offset=0,.size=1024};avr_ioctl(a,AVR_IOCTL_EEPROM_SET,&d);}
static void ee_poke32(int adr,uint32_t v){for(int i=0;i<4;i++)ee_poke(adr+i,(v>>(8*i))&255);}

static void scenario(const char*n){
#define SC(x) else if(!strcmp(n,x))
  if(0){}
  SC("screens"){ee_poke(0x4a,1);reboot();show("standby");run(1700);on();show("on");set(500,500,3700,2700);run(3000);show("coffee cold, heating");flow_ms=30;tap(FN);run(3000);show("shot");tap(FN);run(800);tap(TEA);run(1500);show("hot water");tap(TEA);fn(2,300);show("FN+2");tap(2);show("  key 2 = up");tap(FN);run(300);fn(S,300);show("FN+steam key");tap(FN);run(300);fn(8,300);show("FN+4");tap(2);tap(FN);show("  on, then FN");tap(FN);for(int q=0;q<3;q++)tap(FN);show("  4x FN");for(int q=0;q<4;q++)tap(FN);run(300);set(500,4000,3700,2900);run(8000);show("tank empty A");run(1600);show("tank empty B");}
  SC("survey"){char lb[64]; screens=1;
    ee_save();
    L("standby"); run(4000);
    L("tech menu: hold FN"); keys=FN; run(is116?10600:5600); keys=0; run(1500);
    for(int q=0;q<30;q++){snprintf(lb,sizeof lb,"tech menu step %d",q+1);L(lb);run(1000);tap(1);run(800);tap(2);run(800);tap(FN);run(700);}
    ee_restore(); reboot();
    L("probe test: 4+6 at power-up"); avr_reset(a); set_adc(); keys=8|32; run(5000); keys=0; run(2500);
    L("probe test: key"); tap(1); run(2500); tap(1); run(1500);
    ee_restore(); L("boot"); reboot(); L("standby"); run(2000);
    L("switch on, cold boilers"); thermal=1; Tc=Ts=20; on(); run(420000);
    L("idle, hot"); run(20000);
    L("shot key 1"); flow_ms=30; tap(1); run(12000);
    L("shot key 2"); tap(2); run(14000);
    L("continuous FN"); tap(FN); run(6000); tap(FN); run(3000);
    L("hot water"); tap(TEA); run(5000); tap(TEA); run(3000);
    L("FN+2 coffee temp"); fn(2,1500); tap(1); run(800); tap(2); run(800); tap(FN); run(2500);
    L("FN+3 steam temp"); fn(S,1500); tap(1); run(800); tap(2); run(800); tap(FN); run(2500);
    for(int q=0;q<12;q++){snprintf(lb,sizeof lb,"FN+4 prebrew step %d",q+1);L(lb);if(!q)fn(8,1500);tap(1);run(500);tap(2);run(500);tap(FN);run(800);}
    run(2000);
    L("shot with prebrew"); tap(1); run(12000);
    L("cleaning FN+1"); fn(1,6000); tap(8); run(3000);
    L("teach mode: hold FN"); keys=FN; run(is116?5600:3000); keys=0; run(1500);
    L("teach key 1"); tap(1); run(3000); tap(1); run(3000);
    L("teach hot water"); tap(TEA); run(3000); tap(TEA); run(3000);
    L("teach key 2, no flow"); flow_ms=0; tap(2); run(3000); tap(2); run(3000); flow_ms=30;
    L("user menu: FN"); tap(FN); run(2000); L("user menu: key 3"); tap(4); run(1500);
    for(int q=0;q<35;q++){snprintf(lb,sizeof lb,"user menu step %d",q+1);L(lb);run(900);tap(FN);run(600);}
    L("after user menu"); run(65000);
    thermal=0; set(500,500,3700,2900); run(3000);
    L("tank empty"); set(500,4000,3700,2900); run(9000); set(500,500,3700,2900); run(5000);
    L("steam probe open"); set(500,500,4950,2900); run(9000); set(500,500,3700,2900); run(4000);
    L("steam probe short"); set(500,500,30,2900); run(9000); set(500,500,3700,2900); run(4000);
    L("coffee probe open"); set(500,500,3700,4950); run(9000); set(500,500,3700,2900); run(4000);
    L("coffee probe short"); set(500,500,3700,30); run(9000); set(500,500,3700,2900); run(4000);
    L("boiler filling"); set(4000,500,3700,2900); run(8000);
    L("fill time-out"); run(125000); set(500,500,3700,2900); run(2000);
    L("FN+power off"); fn(P,4000);
    L("on again"); on(); run(4000);
    L("no flow"); flow_ms=0; tap(2); run(15000); tap(2); run(3000); flow_ms=30;
    L("clock stopped"); rtc_fault=4; run(12000); rtc_fault=0; run(3000);
    L("off for drain"); fn(P,4000);
    L("drain: hold FN+1 in standby"); keys=FN|1; run(5600); keys=0; run(8000);
    L("drain: running"); run(15000); tap(1); run(4000);
    L("drain: power key"); tap(P); run(5000); fn(P,3000);
    ee_restore(); ee_poke(0x32,1); ee_poke32(0x59,150);
    for(int i=0;i<16;i++)ee_poke(0x17+i,"0123456789      "[i]);
    L("boot"); reboot(); L("service due + phone, standby"); run(5000); L("service due + phone, on"); on(); run(8000);
    ee_restore(); ee_poke16(0x46,1); L("boot"); reboot(); on();
    L("filter alarm"); flow_ms=4; for(int q=0;q<3;q++){tap(FN);run(9000);tap(FN);run(1000);} run(5000); fn(P,1000); run(5000);
    ee_restore(); ee_poke(2,9); ee_poke16(0x5d,5000); ee_poke(0x72,77); L("boot, corrupt data"); reboot(); run(4000); L("corrupt data, on"); on(); run(4000);
    L("factory reset 1+3+5 at power-up"); avr_reset(a); set_adc(); keys=1|4|16; run(5500); keys=0; run(3000);
    L("boot after factory reset"); reboot(); run(4000);
  }
  SC("alarms2"){ee_save(); screens=1;
    ee_poke(1,4); ee_poke(0x32,1); ee_poke32(0x59,150); for(int i=0;i<16;i++)ee_poke(0x17+i,"0123456789      "[i]);
    L("boot"); reboot(); L("service due, standby"); run(6000); L("service due, on"); on(); run(8000);
    ee_restore(); ee_poke(1,4); ee_poke16(0x46,1); ee_poke16(0x8B,5);
    L("boot"); reboot(); L("filter due, standby"); run(6000); L("filter due, on"); on(); run(8000);
    ee_restore(); ee_poke(1,4); ee_poke(0x4a,1);
    L("boot"); reboot(); on(); run(3000); flow_ms=30; L("shot, timer on"); tap(1); run(6000); show("   mid-shot"); run(6000);
    L("continuous, timer on"); tap(FN); run(4000); show("   mid-shot"); tap(FN); run(2000);
    ee_restore(); ee_poke(1,4); ee_poke(2,9); ee_poke16(0x5d,5000); ee_poke(0x72,77);
    L("boot, corrupt data"); reboot(); run(4000); L("corrupt data, on"); on(); run(6000); L("done");
  }
  SC("detail"){ ee_save(); allc=1; screens=1; char lb[64];
    static const char*tl[]={"language","name","heating","tank","tea water","sensitivity","service cycles","unit","kP","kI","kD","S kP","S kI","S kD","pid band","offset","filter","x","x","x"};
    L("standby colon"); run(5000);
    L("tech: hold FN"); keys=FN; run(is116?10600:5600); keys=0; run(2500);
    for(int q=0;q<17;q++){ snprintf(lb,sizeof lb,"tech %s",tl[q]); L(lb); run(2500);
      int lang=q==0, unit=q==7;
      if(lang||unit){tap(1);run(1500);tap(2);run(1500);}
      else {tap(2);run(1500);tap(2);run(1500);snprintf(lb,sizeof lb,"tech %s hold up",tl[q]);L(lb);keys=2;run(4000);keys=0;run(1500);
            snprintf(lb,sizeof lb,"tech %s hold down",tl[q]);L(lb);keys=1;run(9000);keys=0;run(1500);
            snprintf(lb,sizeof lb,"tech %s down",tl[q]);L(lb);tap(1);run(1500);}
      tap(FN); run(500); }
    L("standby after tech"); run(3000);
    ee_restore(); reboot(); on(); run(2000);
    L("FN+2"); fn(2,2500); tap(2); run(1500); keys=2; run(4000); keys=0; run(1500); keys=1; run(5000); keys=0; run(1500); tap(FN); run(1500);
    L("FN+steam"); fn(S,2500); tap(1); run(1500); keys=1; run(4000); keys=0; run(1500); keys=2; run(5000); keys=0; run(1500); tap(FN); run(1500);
    L("FN+4"); fn(8,2500); tap(2); run(2500);
    for(int q=0;q<8;q++){ snprintf(lb,sizeof lb,"FN+4 time %d",q+1); L(lb); tap(FN); run(2500); tap(2); run(1500); keys=2; run(3000); keys=0; run(1500);}
    L("FN+4 end"); tap(FN); run(3000);
    L("on screen"); run(3000);
  }
  SC("link"){ echo_on=0; module=1; ee_save();
    printf("--- boot, no module yet\n"); run(3000); show_status("standby");
    int before=frames_total; run(5000); printf("    frames in 5 s idle: %d\n",frames_total-before);
    printf("--- module starts, scale live at 300.0 g, power on\n");
    mod_on=1; mod_scale=1; mod_weight=3000; run(500);
    {uint8_t c[1]={1}; mod_send(0x82,c,1);} run(6000); show_status("on");
    printf("--- GET settings and counters\n");
    {uint8_t g[1]={1}; mod_send(0x84,g,1);} run(800); {uint8_t g[1]={2}; mod_send(0x84,g,1);} run(500);
    printf("--- SET coffee 93.0, unit (read only), weight key 1 = 36.0 g, weight 3.0 g (too low), dose key 1 = 200\n");
    {uint8_t s1[3]={1,930&255,930>>8}; mod_send(0x83,s1,3);} run(300);
    {uint8_t s1[3]={40,1,0}; mod_send(0x83,s1,3);} run(300);
    {uint8_t s1[3]={33,360&255,360>>8}; mod_send(0x83,s1,3);} run(300);
    {uint8_t s1[3]={34,30,0}; mod_send(0x83,s1,3);} run(300);
    {uint8_t s1[3]={12,200,0}; mod_send(0x83,s1,3);} run(300);
    printf("--- weight shot: key 1, 0.25 g per pulse\n");
    flow_ms=40; mod_gpp=3; tap(1); before=frames_total; run(8000); printf("    frames during 8 s of shot: %d\n",frames_total-before);
    show_status("after weight shot"); run(3000);
    printf("--- scale off line, key 1: question; key 1 again: volume shot\n");
    mod_scale=0; run(800); tap(1); run(500); show("question"); tap(1); run(15000); show_status("after volume shot");
    printf("--- TEXT whole display 20 s, then a key\n"); mod_scale=1; run(500);
    {uint8_t t[3+32]={2,20,0}; memcpy(t+3,"Hello from the  module on CN8   ",32); mod_send(0x87,t,35);} run(1000); show("text");
    tap(2); run(500); show("after key"); run(1000);
    printf("--- TEXT taking turns, 300 s asked for whole display (clamped)\n");
    {uint8_t t[3+5]={2,44,1}; memcpy(t+3,"Ciao!",5); mod_send(0x87,t,8);} run(1000);
    {uint8_t t[3+5]={1,10,0}; memcpy(t+3,"Turns",5); mod_send(0x87,t,8);} run(1700); show("turns A"); run(1600); show("turns B"); run(300);
    printf("--- CLOCK 07:30 day 2, DEBUG raw, MEMORY 0x300\n");
    {uint8_t c[3]={7,30,2}; mod_send(0x85,c,3);} run(1500);
    {uint8_t d[1]={1}; mod_send(0x86,d,1);} run(300);
    {uint8_t d[4]={2,0x00,0x03,11}; mod_send(0x86,d,4);} run(300);
    printf("--- FN + 4 on the machine, and COMMAND stop during a shot\n");
    fn(8,500); run(2500); {uint8_t s1[3]={39,1,0}; mod_send(0x83,s1,3);} run(500);
    tap(2); run(2000); {uint8_t c[1]={3}; mod_send(0x82,c,1);} run(1000);
    printf("--- module off: switch off from the module first\n");
    {uint8_t c[1]={2}; mod_send(0x82,c,1);} run(1500); mod_on=0; run(1000); show_status("module gone");
    printf("--- jumper on CN8: own frames come back\n");
    echo_on=1; before=frames_total; run(25000); printf("    frames with the jumper in 25 s: %d\n",frames_total-before);
    echo_on=0; before=frames_total; run(15000); printf("    frames after removing it, 15 s: %d\n",frames_total-before);
    printf("--- frames with a bad checksum the machine received: STATUS errors field\n");
    {uint8_t f[10]={0xA5,1,0x84,9,3,0,0}; for(int i=0;i<7;i++)avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT),f[i]);} run(1500); show_status("after a bad frame");
    printf("bad frames seen by the module: %d\n",n_bad);
  }
  SC("limits"){ echo_on=0; module=1; mod_on=1; mod_scale=1; mod_weight=3000; run(3000);
#define SET(id,v) {uint8_t s1[3]={id,(v)&255,(v)>>8}; mod_send(0x83,s1,3); run(250);}
#define CMD(c) {uint8_t c1[1]={c}; mod_send(0x82,c1,1); run(250);}
    printf("--- power on, at once off (too soon), after 10 s off\n"); CMD(1); CMD(2); run(10000); CMD(2); CMD(1);
    run(10500); CMD(1); run(6000);
    printf("--- PID kP (18) and offset (25): read only\n"); SET(18,90); SET(25,110);
    printf("--- dose key 1: any value up to continuous\n"); SET(12,166);
    printf("--- hot water: at most 30 s\n"); SET(17,31); SET(17,30);
    printf("--- the same value again is free\n"); SET(17,30); SET(17,30);
    printf("--- budget: change the coffee temperature until refused\n"); mod_print=1; long done0=ack_count[0]; ack_count[5]=0;
    for(int i=0;i<40;i++){ SET(1,900+i); } mod_print=1;
    printf("    40 different values asked: %ld done, %ld busy (30, minus 3 power switches and 2 settings above)\n",ack_count[0]-done0,ack_count[5]);
    printf("--- TEXT, a key removes it, TEXT again within 10 s (refused), and after\n");
    {uint8_t t[8]={1,60,0,'H','e','l','l','o'}; mod_send(0x87,t,8);} run(1000); tap(2); run(500);
    {uint8_t t[8]={1,60,0,'A','g','a','i','n'}; mod_send(0x87,t,8);} run(10000);
    {uint8_t t[8]={1,60,0,'L','a','t','e','r'}; mod_send(0x87,t,8);} run(500);
    printf("--- CLOCK 07:30:45 day 2\n"); {uint8_t c[4]={7,30,2,45}; mod_send(0x85,c,4);} run(2000);
    {uint8_t d[1]={1}; mod_send(0x86,d,1);} run(500);
  }
  SC("lib"){ echo_on=0; module=1; mod_print=0; gs3_parser_init(&lib_p); uint8_t f[GS3_MAX_FRAME]; uint8_t sq=100;
    run(3000); mod_on=1; mod_scale=1; mod_weight=3000; run(1000);
    raw_send(f,gs3_encode_get(f,sq++,GS3_GET_HELLO)); run(500);
    raw_send(f,gs3_encode_command(f,sq++,GS3_CMD_ON)); run(6000); lib_status_print("on");
    raw_send(f,gs3_encode_get(f,sq++,GS3_GET_SETTINGS)); run(1500);
    printf("    lib VALUES: %d values, coffee %d steam %d dose1 %d weight1 %d backup %d scale %d language %d\n",lib_values,lib_vals[1],lib_vals[2],lib_vals[12],lib_vals[33],lib_vals[38],lib_vals[39],lib_vals[47]);
    raw_send(f,gs3_encode_set(f,sq++,GS3_ID_WEIGHT_1,360)); run(400);
    raw_send(f,gs3_encode_set(f,sq++,GS3_ID_DOSE_1,250)); run(400);
    raw_send(f,gs3_encode_set(f,sq++,GS3_ID_COFFEE_KP,90)); run(400);
    raw_send(f,gs3_encode_clock(f,sq++,6,45,5,30)); run(1500); lib_status_print("clock set");
    flow_ms=40; mod_gpp=3; tap(1); run(8000); lib_status_print("after weight shot");
    raw_send(f,gs3_encode_text(f,sq++,GS3_TEXT_WHOLE,5,"Shot done       36.3 g          ")); run(1000); show("text from the library");
    raw_send(f,gs3_encode_debug_raw(f,sq++)); run(500);
    raw_send(f,gs3_encode_command(f,sq++,GS3_CMD_OFF)); run(2000); lib_status_print("off");
    printf("    library: %d frames decoded, %d STATUS, %u bad\n",lib_frames,lib_status,(unsigned)lib_p.bad);
  }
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
  if(p){avr_eeprom_desc_t g={.ee=NULL,.offset=0,.size=1024};avr_ioctl(a,AVR_IOCTL_EEPROM_GET,&g);fwrite(g.ee,1,1024,p);fclose(p);}
  if(module||screens)printf("lowest stack pointer 0x%X: %d bytes of stack used (RAMEND 0x85F)\n",sp_min,0x85F-sp_min);
  if(thermal)printf("final coffee %.2f steam %.2f\n",Tc,Ts);
  return 0;}
