#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "xc.h"
#include "i2c_bus.h"
#include "config.h"
TestI2CControl testI2CControl;
TestI2CAck testI2CAck;
TestI2CFlags testI2CFlags;
TestI2CErrors testI2CErrors;
TestI2CStatus testI2CStatus;
uint8_t I2C2CLK,I2C2CON2,I2C2SCLPPS,I2C2SDAPPS,RB1PPS,RB2PPS,I2C2CNT,I2C2ADB1,I2C2TXB,I2C2RXB,ODCONB;
static uint32_t now;
static bool completeReadDuringFlagCheck;
static unsigned errorFlagReads;
uint32_t Platform_Millis(void) { return now; }

TestI2CErrors *TestI2C_GetErrors(void)
{
    /* Le materiel peut changer les registres entre deux lectures C.
     * La derniere reception arrive entre le controle BCLIF et NACKIF. */
    if (completeReadDuringFlagCheck && ++errorFlagReads==2u) {
        completeReadDuringFlagCheck=false;
        I2C2CNT=0; I2C2RXB=0x34; I2C2STAT1bits.RXBF=1;
        testI2CErrors.bits.NACKIF=1;
    }
    return &testI2CErrors;
}

static void checkReadCompletesDuringFlagCheck(void)
{
    uint8_t received[2]={0};
    Bus_Init();
    assert(Bus_Start(0x68,NULL,0,received,2)==ST_OK);
    Bus_Update(); I2C2PIRbits.SCIF=1; Bus_Update();
    I2C2CNT=1; I2C2RXB=0x12; I2C2STAT1bits.RXBF=1;
    Bus_Update(); I2C2STAT1bits.RXBF=0;
    completeReadDuringFlagCheck=true; errorFlagReads=0;
    Bus_Update(); I2C2STAT1bits.RXBF=0;
    I2C2PIRbits.PCIF=1; Bus_Update();
    Status status=Bus_GetResult();
    fprintf(stderr,"Fin RX pendant controle flags, statut=%u\n",(unsigned)status);
    assert(status==ST_OK && received[0]==0x12 && received[1]==0x34);
}

static void checkFinalReadNack(bool beforeCopy)
{
    uint8_t received=0;
    Bus_Init();
    assert(Bus_Start(0x68,NULL,0,&received,1)==ST_OK);
    Bus_Update(); /* Demarrer RX. */
    I2C2PIRbits.SCIF=1;
    if (!beforeCopy) Bus_Update();
    I2C2CNT=0; I2C2RXB=0x26; I2C2STAT1bits.RXBF=1;
    if (beforeCopy) I2C2ERRbits.NACKIF=1;
    Bus_Update();
    if (beforeCopy) Bus_Update();
    I2C2STAT1bits.RXBF=0;
    if (!beforeCopy) I2C2ERRbits.NACKIF=1;
    I2C2PIRbits.PCIF=1; Bus_Update();
    Status status=Bus_GetResult();
    fprintf(stderr,"NACK final avant copie=%u, statut=%u\n",(unsigned)beforeCopy,(unsigned)status);
    assert(status==ST_OK && received==0x26);
}

static void checkUnexpectedReadNack(void)
{
    uint8_t received[2]={0};
    Bus_Init();
    assert(Bus_Start(0x68,NULL,0,received,2)==ST_OK);
    Bus_Update();
    I2C2PIRbits.SCIF=1; Bus_Update();
    I2C2ERRbits.NACKIF=1;
    Bus_Update();
    assert(Bus_GetResult()==ST_IO); /* Aucun octet recu : vrai refus d'adresse. */

    assert(Bus_Start(0x68,NULL,0,received,1)==ST_OK);
    Bus_Update(); I2C2PIRbits.SCIF=1; Bus_Update();
    I2C2CNT=0; I2C2RXB=0x26; I2C2STAT1bits.RXBF=1;
    I2C2ERRbits.NACKIF=1; I2C2STAT1bits.RXRE=1;
    Bus_Update();
    assert(Bus_GetResult()==ST_IO); /* Ne jamais masquer une erreur de buffer. */
    I2C2STAT1bits.RXBF=0;

    assert(Bus_Start(0x68,NULL,0,received,1)==ST_OK);
    Bus_Update(); I2C2PIRbits.SCIF=1; Bus_Update();
    I2C2CNT=0; I2C2RXB=0x26; I2C2STAT1bits.RXBF=1;
    I2C2ERRbits.NACKIF=1; Bus_Update();
    I2C2STAT1bits.RXBF=0;
    assert(Bus_GetResult()==ST_BUSY);
    now+=I2C_TIMEOUT_MS; Bus_Update();
    assert(Bus_GetResult()==ST_TIMEOUT); /* NACK normal, mais STOP absent. */
}

int main(void)
{
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    checkFinalReadNack(false);
    checkFinalReadNack(true);
    checkUnexpectedReadNack();
    checkReadCompletesDuringFlagCheck();
    uint8_t tx[]={0x24,0},rx[2]={0};
    Bus_Init();
    assert(Bus_GetResult()==ST_EMPTY && !Bus_IsActive());
    assert(Bus_Start(0x44,NULL,0,NULL,0)==ST_INVALID);
    assert(Bus_Start(0x80,tx,2,NULL,0)==ST_INVALID);
    assert(Bus_Start(0x44,NULL,1,NULL,0)==ST_INVALID);
    assert(Bus_Start(0x44,tx,2,rx,2)==ST_OK && I2C2TXB==0x24);
    assert(Bus_Start(0x44,tx,2,NULL,0)==ST_BUSY);
    I2C2PIRbits.SCIF=1; Bus_Update();
    I2C2STAT1bits.TXBE=1; Bus_Update(); assert(I2C2TXB==0);
    Bus_Update(); /* Attente STOP ecriture. */
    I2C2PIRbits.PCIF=1; Bus_Update(); Bus_Update();
    assert(I2C2ADB1==0x89 && I2C2CNT==2);
    I2C2PIRbits.SCIF=1; Bus_Update();
    I2C2STAT1bits.RXBF=1; I2C2RXB=0xBE; Bus_Update();
    I2C2RXB=0xEF; Bus_Update(); I2C2STAT1bits.RXBF=0;
    assert(Bus_GetResult()==ST_BUSY); /* Les octets seuls ne prouvent pas STOP. */
    I2C2PIRbits.PCIF=1; Bus_Update();
    assert(!Bus_IsActive() && rx[0]==0xBE && rx[1]==0xEF);
    assert(Bus_Start(0x44,tx,2,NULL,0)==ST_BUSY); /* Resultat non consomme. */
    assert(Bus_GetResult()==ST_OK && Bus_GetResult()==ST_EMPTY);
    assert(Bus_Start(0x44,tx,2,NULL,0)==ST_OK);
    I2C2ERRbits.NACKIF=1; Bus_Update();
    assert(Bus_GetResult()==ST_IO && I2C2ERR==0);
    Bus_Diagnostic fault;
    assert(Bus_GetLastError(&fault)==ST_OK && fault.address==0x44 && fault.cause==BUS_FAULT_NACK && !fault.reading);
    assert(Bus_GetLastError(NULL)==ST_INVALID);
    now=UINT32_MAX-20u;
    assert(Bus_Start(0x44,tx,2,NULL,0)==ST_OK);
    for(unsigned i=0;i<1000u;++i) Bus_Update();
    assert(Bus_GetResult()==ST_BUSY); /* Un tour n'est pas une milliseconde. */
    now+=I2C_TIMEOUT_MS-1u; Bus_Update(); assert(Bus_GetResult()==ST_BUSY);
    ++now; Bus_Update(); assert(Bus_GetResult()==ST_TIMEOUT);
    assert(Bus_GetLastError(&fault)==ST_OK && fault.cause==BUS_FAULT_TIMEOUT);
    assert(Bus_Start(0x44,tx,2,NULL,0)==ST_OK);
    I2C2ERRbits.BCLIF=1; Bus_Update(); assert(Bus_GetResult()==ST_IO);
    assert(Bus_Start(0x44,tx,2,NULL,0)==ST_OK);
    I2C2STAT1bits.RXRE=1; Bus_Update(); assert(Bus_GetResult()==ST_IO && !I2C2STAT1bits.RXRE);
    puts("OK: bus I2C, sequence, STOP, NACK, collision, timeout reel et reprise.");
    return 0;
}
