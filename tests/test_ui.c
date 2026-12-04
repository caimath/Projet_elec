#define _CRT_SECURE_NO_WARNINGS
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xc.h"
TestPortA PORTAbits;
TestPortC PORTCbits;
TestLatA LATAbits;
TestLatB LATBbits;
TestLatC LATCbits;
TestPIE0 PIE0bits;
uint8_t ANSELA,ANSELB,ANSELC,LATA,LATB,LATC,TRISA,TRISB,TRISC,ODCONB;
uint8_t U1RXPPS,RC6PPS,U1CON0,U1CON1,U1CON2,IOCAF,IOCCF;
uint16_t U1BRG;
#define main firmwareMain
#include "../main.c"
#undef main

static unsigned clears, starts, reads;
static DL_State fakeSession;
static Status fakeClear=ST_EMPTY;
static Status fakeAcquisition=ST_EMPTY;
static Acquisition_Source fakeFailureSource=ACQ_SOURCE_NONE;
static Bus_Diagnostic fakeBusError;
static uint32_t now;
void Platform_InitTime(void) {}
uint32_t Platform_Millis(void) { return now; }
void Bus_Init(void) {}
bool Bus_IsActive(void) { return false; }
Status Bus_GetLastError(Bus_Diagnostic *out)
{
    if (fakeBusError.cause==BUS_FAULT_NONE) return ST_EMPTY;
    *out=fakeBusError; return ST_OK;
}
Status EEPROM_Init(void) { return ST_OK; }
Status Acquisition_Init(void) { return ST_OK; }
void Acquisition_Update(void) {}
Status Acquisition_GetStatus(void) { return fakeAcquisition; }
Acquisition_Source Acquisition_GetFailureSource(void) { return fakeFailureSource; }
Status Acquisition_Request(void) { return ST_BUSY; }
Status Acquisition_GetResult(Mesure *out) { (void)out; return ST_BUSY; }
Status Acquisition_GetLatest(Mesure *out) { (void)out; return ST_EMPTY; }
void DL_Init(void) {}
void DL_Update(void) {}
Status DL_RequestMount(void) { return ST_OK; }
Status DL_GetStatus(void) { return fakeClear==ST_BUSY ? ST_BUSY : ST_OK; }
Status DL_GetMetadata(DL_Metadata *out) { *out=(DL_Metadata){0,5,6}; return ST_OK; }
uint16_t DL_GetCapacity(void) { return 120; }
Status DL_RequestClear(void) { ++clears; fakeClear=ST_BUSY; return ST_OK; }
Status DL_GetClearResult(void) { return fakeClear; }
Status DL_RequestReadIndex(uint16_t index) { (void)index; ++reads; return ST_OK; }
Status DL_GetRecord(MeteoRecord *out) { *out=(MeteoRecord){24,65,163,0}; return ST_OK; }
uint16_t Record_PressureHpa(const MeteoRecord *out) { return (uint16_t)(out->pression+850u); }
void Session_Init(uint32_t (*millis)(void)) { (void)millis; }
Status Session_Start(const DL_Config *cfg) { assert(cfg->nombreMesures==6); ++starts; fakeSession=DL_WAIT; return ST_OK; }
void Session_Stop(void) { fakeSession=DL_IDLE; }
void Session_Update(void) {}
Status Session_GetResult(void) { return ST_OK; }
DL_State Session_GetState(void) { return fakeSession; }
uint16_t Session_GetCompleted(void) { return 0; }
Status RTC_GetLatest(DateTime *out) { *out=(DateTime){2026,12,4,10,0,0}; return ST_OK; }
Status RTC_Set(const DateTime *date) { (void)date; return ST_OK; }
void RTC_Update(void) {}
Status RTC_GetSetResult(void) { return ST_OK; }

int main(void)
{
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    PORTAbits.RA6=PORTAbits.RA7=PORTCbits.RC0=PORTCbits.RC1=1;
    assert(pollButtons(0)==0);
    PORTCbits.RC0=0;
    assert(pollButtons(1)==0 && pollButtons(22)==0);
    PORTCbits.RC0=1;
    assert(pollButtons(23)==0 && pollButtons(44)==OK);
    /* Les rebonds plus courts que 20 ms ne produisent pas de commande. */
    PORTCbits.RC0=0; assert(pollButtons(45)==0);
    PORTCbits.RC0=1; assert(pollButtons(50)==0 && pollButtons(75)==0);
    screen=DL_MENU; loggerCursor=4;
    handleButton(OK); assert(screen==CLEAR_CONFIRM && clears==0);
    handleButton(BACK); assert(screen==DL_MENU && clears==0);
    handleButton(OK); handleButton(OK);
    assert(clears==1 && fakeClear==ST_BUSY);
    fakeClear=ST_IO; updateServices(100);
    assert(screen==MESSAGE && messageStatus==ST_IO && !clearing);
    fakeClear=ST_EMPTY;
    /* Une commande Start attend que l'acquisition d'affichage soit consommee. */
    screen=DL_MENU; loggerCursor=0; refreshPending=true;
    handleButton(OK); updateServices(101); assert(starts==0 && startRequested);
    refreshPending=false; updateServices(102); assert(starts==1 && !startRequested);
    screen=RECORD_VIEW; reading=false; requestRecordRead();
    assert(reads==0 && messageStatus==ST_BUSY);
    fakeSession=DL_IDLE; reading=false; requestRecordRead(); assert(reads==1);
    screen=COUNT_EDIT; config.nombreMesures=120;
    handleButton(UP); assert(config.nombreMesures==1);
    handleButton(DOWN); assert(config.nombreMesures==120);
    char firstLine[17],secondLine[17];
    screen=SENSORS; fakeAcquisition=ST_IO; updateServices(200);
    render(firstLine,secondLine);
    assert(strcmp(firstLine,"Capteurs ST:4")==0 && strcmp(secondLine,"Communication")==0);
    screen=RECORD_VIEW; recordIndex=1; readStatus=ST_OK;
    displayedRecord=(MeteoRecord){0,0,0,ST_IO};
    render(firstLine,secondLine);
    assert(strcmp(firstLine,"#2 mesure ST:4")==0 && strcmp(secondLine,"Erreur capteurs")==0);
    readStatus=ST_IO; render(firstLine,secondLine);
    assert(strcmp(firstLine,"EEPROM ST:4")==0 && strcmp(secondLine,"OK: relire")==0);
    reading=false;
    unsigned readsBefore=reads;
    handleButton(OK);
    assert(reads==readsBefore+1u && reading && readStatus==ST_BUSY);
    fakeFailureSource=ACQ_SOURCE_PRESSURE;
    fakeBusError=(Bus_Diagnostic){0x76,BUS_FAULT_NACK,0};
    screen=SENSORS; render(firstLine,secondLine);
    assert(strcmp(firstLine,"BMP280 ST:4")==0 && strcmp(secondLine,"I2C 76W NACK")==0);
    refreshStatus=ST_TIMEOUT; render(firstLine,secondLine);
    assert(strcmp(firstLine,"BMP280 ST:3")==0 && strcmp(secondLine,"Delai depasse")==0);
    puts("OK: boutons, anti-rebond, confirmation Clear, erreurs et arbitrage du menu.");
    return 0;
}
