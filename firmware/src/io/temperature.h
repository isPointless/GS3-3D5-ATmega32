/* temperature.h - from the reading of the analog input to 0.1 C. */
#ifndef TEMPERATURE_H
#define TEMPERATURE_H
#include <stdint.h>

#define READING_LAST 885                /* about 152 C; above it is a fault */

uint16_t temperature_from_reading(uint8_t boiler, uint16_t reading);
#endif
