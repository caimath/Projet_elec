#include "platform_time.h"
#include "uart1.h"
#include <xc.h>

static volatile uint32_t milliseconds;

void Platform_InitTime(void)
{
    milliseconds = 0;
    T0CON0 = 0;
    T0CON1 = 0x46; /* Fosc/4, prescaler 1:64, 250 kHz a 64 MHz. */
    TMR0H = 249; TMR0L = 0; /* 250 ticks = 1 ms. */
    PIR3bits.TMR0IF = 0; PIE3bits.TMR0IE = 1;
    T0CON0 = 0x80; /* 8 bits, postscaler 1:1, actif. */
    INTCON0bits.GIE = 1;
}

uint32_t Platform_Millis(void)
{
    uint32_t value;
    uint8_t enabled = INTCON0bits.GIE;
    INTCON0bits.GIE = 0;
    value = milliseconds;
    INTCON0bits.GIE = enabled;
    return value;
}

void __interrupt() stationInterrupt(void)
{
    UART1_OnInterrupt();
    if (PIE3bits.TMR0IE && PIR3bits.TMR0IF) {
        PIR3bits.TMR0IF = 0;
        ++milliseconds;
    }
}
