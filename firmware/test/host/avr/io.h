#pragma once
#include <stdint.h>
#define _BV(b) (1<<(b))
extern volatile uint8_t PORTA,PORTB,PORTC,PORTD,DDRA,DDRB,DDRC,DDRD,PINA,PINB,PIND,TCNT0,TCCR0,TIMSK;
enum{PA4=4,PA5,PA6,PA7};enum{PC0,PC1,PC2,PC3,PC4,PC5,PC6,PC7};enum{PD0,PD1,PD2,PD3,PD4,PD5,PD6,PD7};
enum{CS00,CS01,TOIE0=0};
