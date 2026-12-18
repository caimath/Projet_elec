#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "xc.h"
#include "uart1.h"

TestIntcon0 INTCON0bits;
TestPIE3 PIE3bits;
TestUartFIFO U1FIFObits;
TestUartErrors U1ERRIRbits;
uint8_t U1RXPPS,RC6PPS,U1CON0,U1CON1,U1CON2,U1ERRIE,U1TXB,ANSELC,TRISC;
uint16_t U1BRG;
static uint8_t input;
static unsigned hardwareReads;
uint8_t TestUART_ReadHardware(void)
{
    assert(!U1FIFObits.RXBE);
    ++hardwareReads;
    U1FIFObits.RXBE=1; U1ERRIRbits.FERIF=0;
    return input;
}
static void receive(uint8_t byte)
{
    input=byte; U1FIFObits.RXBE=0; UART1_OnInterrupt();
}
int main(void)
{
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    uint8_t byte;
    INTCON0bits.GIE=1; TRISC=0x93; ANSELC=0xFF;
    UART1_Init();
    assert(U1CON0==0xB0 && U1CON1==0x80 && U1CON2==0x80 && U1BRG==1666);
    assert(INTCON0bits.GIE==1 && PIE3bits.U1RXIE && !PIE3bits.U1TXIE && TRISC==0x93);
    assert(UART1_ReadByte(NULL)==ST_INVALID && UART1_ReadByte(&byte)==ST_EMPTY);
    for (unsigned n=0;n<1000u;++n) {
        receive((uint8_t)n);
        assert(UART1_ReadByte(&byte)==ST_OK && byte==(uint8_t)n);
        assert(UART1_ReadByte(&byte)==ST_EMPTY);
    }
    for (unsigned n=0;n<64u;++n) receive((uint8_t)n);
    assert(UART1_ReadByte(&byte)==ST_IO && UART1_ReadByte(&byte)==ST_EMPTY);
    receive('X'); assert(UART1_ReadByte(&byte)==ST_OK && byte=='X');
    U1ERRIRbits.FERIF=1; receive('Y');
    assert(UART1_ReadByte(&byte)==ST_IO && UART1_ReadByte(&byte)==ST_EMPTY);
    unsigned before=hardwareReads;
    U1FIFObits.RXBE=0; U1ERRIRbits.RXFOIF=1; UART1_OnInterrupt();
    assert(hardwareReads==before+1u && U1FIFObits.RXBE);
    assert(!U1ERRIRbits.RXFOIF && UART1_ReadByte(&byte)==ST_IO);
    U1FIFObits.TXBF=1; assert(UART1_WriteByte('A')==ST_BUSY);
    U1FIFObits.TXBF=0; assert(UART1_WriteByte('A')==ST_OK && U1TXB=='A');
    U1CON1=0; assert(UART1_WriteByte('B')==ST_IO && U1TXB=='A');
    INTCON0bits.GIE=0; UART1_Init(); receive('Z');
    assert(UART1_ReadByte(&byte)==ST_OK && !INTCON0bits.GIE);
    puts("OK: UART1 9600 8N1, RX interrupt, tampon, erreurs, reprise et TX non bloquant.");
    return 0;
}
