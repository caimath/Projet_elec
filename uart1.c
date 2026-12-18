#include "uart1.h"
#include "config.h"
#include <xc.h>
#include <stddef.h>

enum { RX_SIZE = 64, RX_MASK = RX_SIZE - 1 };
static volatile uint8_t received[RX_SIZE], head, tail;
static volatile bool lost;

void UART1_Init(void)
{
    uint8_t enabled = INTCON0bits.GIE;
    INTCON0bits.GIE = 0;
    U1CON1 = 0; head = tail = 0; lost = false;
    ANSELC &= 0x3Fu; TRISC = (uint8_t)((TRISC & 0xBFu) | 0x80u);
    U1RXPPS = 0x17; RC6PPS = 0x13;
    U1CON0 = 0xB0; /* BRGS=1, TXEN=1, RXEN=1, mode asynchrone 8 bits. */
    U1CON2 = 0x80; /* 1 stop, sans flow control, rester synchronise si overflow. */
    U1BRG = UART_BRG_VALUE; U1ERRIE = 0;
    U1FIFObits.RXBE = 1; U1FIFObits.TXBE = 1;
    U1ERRIRbits.RXFOIF = 0;
    U1CON1 = 0x80;
    PIE3bits.U1TXIE = 0; PIE3bits.U1RXIE = 1;
    INTCON0bits.GIE = enabled;
}

void UART1_OnInterrupt(void)
{
    if (!PIE3bits.U1RXIE) return;
    if (U1ERRIRbits.RXFOIF) {
        /* Lire et vider RX avant RXFOIF. Ne pas faire BSF sur RXBE :
         * le read-modify-write de U1FIFO peut aussi ecrire TXBE=1
         * et perdre un octet en emission (datasheet, section 31.11.2). */
        for (uint8_t i = 0; i < 4u && !U1FIFObits.RXBE; ++i) {
            uint8_t discarded = U1RXB;
            (void)discarded;
        }
        U1ERRIRbits.RXFOIF = 0; lost = true;
        return;
    }
    for (uint8_t i = 0; i < 4u && !U1FIFObits.RXBE; ++i) {
        bool bad = U1ERRIRbits.FERIF != 0;
        uint8_t byte = U1RXB;
        uint8_t next = (uint8_t)((head + 1u) & RX_MASK);
        if (bad || next == tail) { lost = true; continue; }
        received[head] = byte; head = next;
    }
}

Status UART1_ReadByte(uint8_t *out)
{
    Status status = ST_EMPTY;
    uint8_t enabled;
    if (out == NULL) return ST_INVALID;
    enabled = INTCON0bits.GIE; INTCON0bits.GIE = 0;
    if (lost) { tail = head; lost = false; status = ST_IO; }
    else if (head != tail) {
        *out = received[tail]; tail = (uint8_t)((tail + 1u) & RX_MASK); status = ST_OK;
    }
    INTCON0bits.GIE = enabled;
    return status;
}

Status UART1_WriteByte(uint8_t byte)
{
    if ((U1CON1 & 0x80u) == 0u) return ST_IO;
    if (U1FIFObits.TXBF) return ST_BUSY;
    U1TXB = byte;
    return ST_OK;
}
