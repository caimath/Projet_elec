#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "acquisition.h"
#include "group_sensors.h"
#include "datalogger.h"
#include "session.h"
#include "ds1307.h"
#include "config.h"
#include "i2c_bus.h"

static uint32_t milliseconds, busStarted;
static bool busActive, alternate, corruptSht, measuringForever, timeoutRtc;
static uint8_t address, tx[8], txLength, *rx, rxLength;
static uint8_t rtc[]={0,0x30,9,5,4,0x12,0x26};
static uint8_t memory[EE_SIZE];
static unsigned transactions, shtCommands, shtReads;

uint32_t Platform_Millis(void) { return milliseconds; }
void Bus_Init(void) { busActive=false; }
Status Bus_Start(uint8_t addr,const uint8_t *output,uint8_t count,uint8_t *input,uint8_t length)
{
    if (busActive) return ST_BUSY;
    assert(count<=sizeof tx);
    if (count) memcpy(tx,output,count);
    address=addr; txLength=count; rx=input; rxLength=length;
    busActive=true; busStarted=milliseconds; ++transactions;
    if (addr==SHT30_ADDR7) { if (count) ++shtCommands; else ++shtReads; }
    return ST_OK;
}
void Bus_Update(void) {}
bool Bus_IsActive(void) { return busActive; }
static void pack20(uint8_t *p,uint32_t n) { p[0]=(uint8_t)(n>>12); p[1]=(uint8_t)(n>>4); p[2]=(uint8_t)(n<<4); }
Status Bus_GetResult(void)
{
    static const int32_t calibration[]={27504,26435,-1000,36477,-10685,3024,2855,140,-7,15500,-14600,6000};
    if (!busActive) return ST_EMPTY;
    if ((uint32_t)(milliseconds-busStarted)<2u) return ST_BUSY;
    if (timeoutRtc && address==RTC_I2C_ADDR7 && (uint32_t)(milliseconds-busStarted)<I2C_TIMEOUT_MS) return ST_BUSY;
    busActive=false;
    if (timeoutRtc && address==RTC_I2C_ADDR7) return ST_TIMEOUT;
    if (address==RTC_I2C_ADDR7) {
        if (rxLength) { assert(rxLength==7); memcpy(rx,rtc,7); }
        else { assert(txLength==8 && tx[0]==0); memcpy(rtc,tx+1,7); }
    } else if (address==BMP280_ADDR7 || address==BMP280_ALT_ADDR7) {
        if (alternate && address==BMP280_ADDR7) return ST_IO;
        if (rxLength) {
            switch(tx[0]) {
            case 0xD0: rx[0]=0x58; break;
            case 0x88:
                assert(rxLength==24);
                for (uint8_t i=0;i<12u;++i) {
                    uint16_t n=(uint16_t)calibration[i]; rx[2u*i]=(uint8_t)n; rx[2u*i+1u]=(uint8_t)(n>>8);
                }
                break;
            case 0xF3: rx[0]=measuringForever ? 8u : 0u; break;
            case 0xF7: assert(rxLength==6); pack20(rx,415148); pack20(rx+3,519888); break;
            default: assert(false);
            }
        }
    } else {
        assert(address==SHT30_ADDR7);
        if (rxLength) {
            const uint8_t frame[]={0xBE,0xEF,0x92,0xBE,0xEF,0x92};
            assert(rxLength==6); memcpy(rx,frame,6); if (corruptSht) rx[2]^=1;
        } else assert(txLength==2 && tx[0]==0x24 && tx[1]==0);
    }
    return ST_OK;
}
Status EEPROM_ReadByte(uint16_t a,uint8_t *out) { assert(a<EE_SIZE); *out=memory[a]; return ST_OK; }
Status EEPROM_WriteByte(uint16_t a,uint8_t n) { assert(a<EE_SIZE); memory[a]=n; return ST_OK; }

static void tick(void)
{
    ++milliseconds; Acquisition_Update(); DL_Update(); Session_Update();
}
static Status acquisition(Mesure *out)
{
    assert(Acquisition_Request()==ST_OK);
    Status status=ST_BUSY;
    for (unsigned i=0;i<1000u && status==ST_BUSY;++i) {
        ++milliseconds; Acquisition_Update(); status=Acquisition_GetResult(out);
    }
    return status;
}

int main(void)
{
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    Mesure value, latest;
    DateTime date={2026,12,4,10,20,30};
    DL_Config settings={1,6};
    MeteoRecord stored;
    DL_Metadata metadata;
    memset(memory,0xFF,sizeof memory); Bus_Init(); DL_Init();
    Session_Init(Platform_Millis);
    assert(Acquisition_Init()==ST_OK);
    assert(acquisition(&value)==ST_OK && value.bmp.pression==10070 && value.sht.temperature==8550);
    assert(Acquisition_GetResult(&latest)==ST_EMPTY);
    corruptSht=true; value.sht.temperature=123;
    assert(acquisition(&value)==ST_CORRUPT && value.sht.temperature==123);
    assert(Acquisition_GetLatest(&latest)==ST_OK && latest.sht.temperature==8550);
    corruptSht=false; alternate=true;
    assert(Acquisition_Init()==ST_OK && acquisition(&value)==ST_OK);
    measuringForever=true;
    assert(acquisition(&value)==ST_TIMEOUT);
    measuringForever=false;
    assert(acquisition(&value)==ST_OK);
    timeoutRtc=true; assert(acquisition(&value)==ST_TIMEOUT); timeoutRtc=false;
    assert(acquisition(&value)==ST_OK);

    /* Attendre sans avancer l'horloge ne doit pas simuler 20 millisecondes. */
    unsigned readsBefore=shtReads;
    assert(GroupSHT_Start()==ST_OK);
    while (!busActive) GroupSHT_Update();
    milliseconds+=2; GroupSHT_Update();
    for (unsigned i=0;i<1000u;++i) GroupSHT_Update();
    assert(shtReads==readsBefore);
    GroupSHT_Data native;
    for (unsigned i=0;i<100u && GroupSHT_GetResult(&native)==ST_BUSY;++i) { ++milliseconds; GroupSHT_Update(); }
    assert(shtReads==readsBefore+1u);

    assert(RTC_Set(&date)==ST_OK && RTC_StartRead()==ST_BUSY);
    Status setStatus=ST_BUSY;
    for (unsigned i=0;i<100u && setStatus==ST_BUSY;++i) { ++milliseconds; RTC_Update(); setStatus=RTC_GetSetResult(); }
    assert(setStatus==ST_OK && acquisition(&value)==ST_OK);
    assert(RTC_GetLatest(&date)==ST_OK && date.heures==10 && date.minutes==20 && date.secondes==30);

    assert(DL_RequestMount()==ST_OK);
    for (unsigned i=0;i<100u && DL_GetStatus()==ST_BUSY;++i) tick();
    assert(Session_Start(&settings)==ST_OK);
    for (unsigned i=0;i<7000u && Session_GetState()!=DL_IDLE;++i) tick();
    assert(Session_GetState()==DL_IDLE && Session_GetCompleted()==6u);
    assert(DL_GetMetadata(&metadata)==ST_OK && metadata.count==6u && metadata.interval_s==1u);
    for (uint16_t i=0;i<6u;++i) {
        assert(DL_RequestReadIndex(i)==ST_OK);
        for (unsigned n=0;n<10u && DL_GetStatus()==ST_BUSY;++n) tick();
        assert(DL_GetRecord(&stored)==ST_OK && stored.temperature==85 && stored.humidite==75 && stored.pression==157);
    }
    /* Les memes pilotes et l'API centrale doivent traverser plusieurs purges
     * sans acquisition concurrente ni retour aux anciens records. */
    assert(DL_RequestClear()==ST_OK);
    for (unsigned i=0;i<2000u && DL_GetStatus()==ST_BUSY;++i) tick();
    assert(DL_GetClearResult()==ST_OK);
    unsigned commandsBefore=shtCommands, cycles=0;
    uint16_t previousCount=0;
    assert(Session_StartAuto(&settings,3)==ST_OK);
    for (unsigned i=0;i<8000u;++i) {
        tick();
        assert(DL_GetMetadata(&metadata)==ST_OK);
        if (metadata.count<previousCount) ++cycles;
        previousCount=metadata.count;
        assert(Session_GetState()!=DL_ERROR && metadata.count<=3u);
    }
    assert(cycles==2u && shtCommands>=commandsBefore+8u);
    Session_Stop();
    for (unsigned i=0;i<1000u && Session_GetState()!=DL_IDLE;++i) tick();
    assert(Session_GetState()==DL_IDLE && DL_GetMetadata(&metadata)==ST_OK && metadata.count>0u);
    for (uint16_t i=0;i<metadata.count;++i) {
        assert(DL_RequestReadIndex(i)==ST_OK);
        for (unsigned n=0;n<10u && DL_GetStatus()==ST_BUSY;++n) tick();
        assert(DL_GetRecord(&stored)==ST_OK && stored.erreur==ST_OK && stored.temperature==85 && stored.pression==157);
    }
    assert(transactions>0u && shtCommands==shtReads);
    puts("OK: pilotes du groupe, API, EEPROM, cycles automatiques, reprise et RTC Set.");
    return 0;
}
