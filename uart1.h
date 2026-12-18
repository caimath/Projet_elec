#ifndef STATION_UART1_H
#define STATION_UART1_H
#include "types.h"

/* UART1 : RC6 TX, RC7 RX, 9600 8N1. Reception tamponnee par interruption. */
void UART1_Init(void);
void UART1_OnInterrupt(void);
Status UART1_ReadByte(uint8_t *out);
Status UART1_WriteByte(uint8_t byte);
#endif
