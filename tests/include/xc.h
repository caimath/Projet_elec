#ifndef STATION_TEST_XC_H
#define STATION_TEST_XC_H
/* GPIO/delais uniquement pour le test PC du main ; jamais dans le projet PIC. */
#include <stdint.h>
typedef struct { uint8_t RA0, RA1, RA2, RA3, RA4, RA5, RA6, RA7; } TestPortA;
typedef struct { uint8_t RC0, RC1; } TestPortC;
typedef struct { uint8_t LATB3, LATB4, LATB5; } TestLatB;
typedef struct { uint8_t LATA0,LATA1,LATA2,LATA3,LATA4,LATA5; } TestLatA;
typedef struct { uint8_t LATC2; } TestLatC;
typedef struct { uint8_t IOCIE; } TestPIE0;
extern TestPortA PORTAbits;
extern TestPortC PORTCbits;
extern TestLatB LATBbits;
extern TestLatA LATAbits;
extern TestLatC LATCbits;
extern TestPIE0 PIE0bits;
extern uint8_t U1RXPPS,RC6PPS,U1CON0,U1CON1,U1CON2,IOCAF,IOCCF;
extern uint16_t U1BRG;
typedef struct { uint8_t GIE; } TestIntcon0;
typedef struct { uint8_t U1RXIE,U1TXIE,TMR0IE; } TestPIE3;
typedef struct { uint8_t RXBE,TXBE,TXBF; } TestUartFIFO;
typedef struct { uint8_t RXFOIF,FERIF; } TestUartErrors;
extern TestIntcon0 INTCON0bits;
extern TestPIE3 PIE3bits;
extern TestUartFIFO U1FIFObits;
extern TestUartErrors U1ERRIRbits;
extern uint8_t U1ERRIE,U1TXB;
uint8_t TestUART_ReadHardware(void);
#define U1RXB TestUART_ReadHardware()
typedef union { uint8_t value; struct { unsigned MODE:3,MDR:1,CSTR:1,S:1,RSEN:1,EN:1; } bits; } TestI2CControl;
typedef union { uint8_t value; struct { unsigned ACKCNT:1; } bits; } TestI2CAck;
typedef union { uint8_t value; struct { unsigned SCIF:1,PCIF:1; } bits; } TestI2CFlags;
typedef union { uint8_t value; struct { unsigned NACKIF:1,BCLIF:1; } bits; } TestI2CErrors;
typedef union { uint8_t value; struct { unsigned RXBF:1,unused1:1,CLRBF:1,RXRE:1,unused2:1,TXBE:1,unused3:1,TXWE:1; } bits; } TestI2CStatus;
extern TestI2CControl testI2CControl;
extern TestI2CAck testI2CAck;
extern TestI2CFlags testI2CFlags;
extern TestI2CErrors testI2CErrors;
TestI2CErrors *TestI2C_GetErrors(void);
extern TestI2CStatus testI2CStatus;
extern uint8_t I2C2CLK,I2C2CON2,I2C2SCLPPS,I2C2SDAPPS,RB1PPS,RB2PPS,I2C2CNT,I2C2ADB1,I2C2TXB,I2C2RXB;
#define I2C2CON0 testI2CControl.value
#define I2C2CON0bits testI2CControl.bits
#define I2C2CON1 testI2CAck.value
#define I2C2CON1bits testI2CAck.bits
#define I2C2PIR testI2CFlags.value
#define I2C2PIRbits testI2CFlags.bits
#define I2C2ERR testI2CErrors.value
#define I2C2ERRbits (TestI2C_GetErrors()->bits)
#define I2C2STAT1bits testI2CStatus.bits
extern uint8_t ANSELA, ANSELB, ANSELC, LATA, LATB, LATC;
extern uint8_t TRISA, TRISB, TRISC, ODCONB;
#define __delay_ms(x) ((void)(x))
#define __delay_us(x) ((void)(x))
#endif
