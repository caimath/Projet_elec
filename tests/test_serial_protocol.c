#define _CRT_SECURE_NO_WARNINGS
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "serial_protocol.h"
#include "datalogger.h"
#include "session.h"
#include "acquisition.h"
#include "config.h"

static uint8_t memory[EE_SIZE];
static char input[512], output[65536];
static unsigned inputSize,inputPosition,outputSize,budget,starts,recordReads;
static uint32_t now;
static bool blocked,readFailure,readBlocked,active,receiveError,writeFailure;
static Status sourceStatus=ST_OK, latestStatus=ST_OK;
static Mesure source={849346200UL,{2345,10132},{2452,6520}};
static uint32_t millis(void) { return now; }
Status EEPROM_ReadByte(uint16_t address,uint8_t *out)
{
    assert(address<EE_SIZE);
    if (address>=HEADER_SIZE) { ++recordReads; if (readBlocked) return ST_BUSY; }
    if (readFailure && address>=HEADER_SIZE) return ST_IO;
    *out=memory[address]; return ST_OK;
}
Status EEPROM_WriteByte(uint16_t address,uint8_t byte)
{
    assert(address<EE_SIZE); memory[address]=byte; return ST_OK;
}
Status Acquisition_Request(void) { assert(!active); active=true; ++starts; return ST_OK; }
Status Acquisition_GetResult(Mesure *out)
{
    assert(active); active=false;
    if (sourceStatus==ST_OK) *out=source;
    return sourceStatus;
}
Status Acquisition_GetLatest(Mesure *out)
{
    if (latestStatus==ST_OK) *out=source;
    return latestStatus;
}
static Status readByte(uint8_t *out)
{
    if (receiveError) { receiveError=false; return ST_IO; }
    if (inputPosition==inputSize) return ST_EMPTY;
    *out=(uint8_t)input[inputPosition++]; return ST_OK;
}
static Status writeByte(uint8_t byte)
{
    if (writeFailure) return ST_IO;
    if (blocked || !budget) return ST_BUSY;
    --budget; assert(outputSize+1u<sizeof output);
    output[outputSize++]=(char)byte; output[outputSize]='\0'; return ST_OK;
}
Status UART1_ReadByte(uint8_t *out) { return readByte(out); }
Status UART1_WriteByte(uint8_t byte) { return writeByte(byte); }
static const SerialTransport transport={readByte,writeByte};
static void tick(void)
{
    ++now; budget=1; DL_Update(); SerialProtocol_Update(true); Session_Update();
}
static void feed(const char *text)
{
    assert(inputPosition==inputSize && strlen(text)<sizeof input);
    strcpy(input,text); inputSize=(unsigned)strlen(text); inputPosition=0;
    outputSize=0; output[0]='\0';
}
static void receiveReply(const char *marker)
{
    for (unsigned n=0;n<100000u;++n) {
        tick();
        if (strstr(output,marker) && outputSize && output[outputSize-1u]=='\n') return;
    }
    assert(!"Reponse UART absente ou tronquee");
}
static void finishStorage(void)
{
    for (unsigned n=0;n<3000u && DL_GetStatus()==ST_BUSY;++n) tick();
    assert(DL_GetStatus()!=ST_BUSY);
}
static void reset(void)
{
    DL_Init(); Session_Init(millis);
    assert(SerialProtocol_InitWithTransport(&transport,millis)==ST_OK);
    inputSize=inputPosition=outputSize=0; output[0]='\0';
    now=0; blocked=readFailure=active=false; starts=0; sourceStatus=latestStatus=ST_OK;
    assert(DL_RequestMount()==ST_OK); finishStorage();
}
int main(void)
{
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    memset(memory,0xFF,sizeof memory); reset();
    assert(SerialProtocol_InitWithTransport(NULL,millis)==ST_INVALID);
    feed("\r\n\n"); for (unsigned n=0;n<10u;++n) tick(); assert(outputSize==0u);
    feed("LI"); for (unsigned n=0;n<10u;++n) tick(); assert(outputSize==0u);
    feed("VE 42\r\n"); receiveReply("\"type\":\"live\"");
    assert(strstr(output,"\"id\":42") && strstr(output,"\"temp_centi_c\":2452") && strstr(output,"\"cached\":true"));
    latestStatus=ST_EMPTY; feed("LIVE\n"); receiveReply("\"type\":\"live\"");
    assert(strstr(output,"\"status\":6") && !strstr(output,"temp_centi_c")); latestStatus=ST_OK;
    feed("STATUS 7\n"); receiveReply("\"type\":\"status\""); assert(strstr(output,"\"capacity\":120"));
    feed("DUMP 8\n"); receiveReply("\"type\":\"end\"");
    assert(strstr(output,"\"type\":\"begin\"") && strstr(output,"\"sent\":0,\"count\":0"));
    const char *invalid[]={"BAD\n","LIVE 65536\n","LIVE -1\n","LIVE 1 extra\n","LI\rVE\n","LIVE \n",
                           "THIS_LINE_IS_MUCH_TOO_LONG_FOR_THE_COMMAND_BUFFER\n"};
    for (unsigned n=0;n<sizeof invalid/sizeof invalid[0];++n) {
        feed(invalid[n]); receiveReply("\"type\":\"error\""); assert(strstr(output,"\"status\":2"));
    }
    receiveError=true; feed("LIVE 18\n"); receiveReply("\"type\":\"error\"");
    assert(strstr(output,"\"status\":4"));
    feed("STATUS 19\n"); receiveReply("\"type\":\"status\""); assert(strstr(output,"\"id\":19"));
    feed("DUMP 9\n"); budget=1; SerialProtocol_Update(false);
    receiveReply("\"type\":\"error\""); assert(strstr(output,"\"status\":1"));
    assert(DL_SetInterval(60)==ST_OK);
    for (unsigned n=0;n<120u;++n) {
        source.sht.temperature=n==0u ? -525 : 2452; sourceStatus=n==20u ? ST_IO : ST_OK;
        assert(DL_RequestRecord()==ST_OK); finishStorage();
    }
    sourceStatus=ST_OK; feed("DUMP 65535\n");
    while (!strstr(output,"\"type\":\"begin\"")) tick();
    DL_Metadata metadata;
    assert(DL_RequestClear()==ST_BUSY && DL_RequestReset()==ST_BUSY && DL_RequestRecord()==ST_BUSY);
    assert(DL_RequestMount()==ST_BUSY && DL_SetInterval(2)==ST_BUSY && DL_BeginReadout(&metadata)==ST_BUSY);
    receiveReply("\"type\":\"end\"");
    assert(starts==120u && strstr(output,"\"sent\":120,\"count\":120"));
    assert(strstr(output,"\"temp_centi_c\":-500") && strstr(output,"\"pressure_deci_hpa\":10130"));
    assert(strstr(output,"\"index\":20,\"status\":4,\"temp_centi_c\":null"));
    FILE *transcript=fopen("tests/bin/uart_dump.jsonl","wb"); assert(transcript);
    assert(fwrite(output,1,outputSize,transcript)==outputSize); fclose(transcript);

    /* Un UART bloque ne peut pas conserver indefiniment le verrou EEPROM. */
    feed("DUMP 10\n"); while (outputSize<20u) tick(); blocked=true;
    now+=SERIAL_DUMP_TIMEOUT_MS; tick(); assert(!SerialProtocol_IsExporting());
    assert(DL_RequestReset()==ST_OK); blocked=false;
    receiveReply("\"type\":\"end\""); assert(strstr(output,"\"status\":3")); finishStorage();
    assert(DL_SetInterval(1)==ST_OK && DL_RequestRecord()==ST_OK); finishStorage();
    readFailure=true; feed("DUMP 11\n"); receiveReply("\"type\":\"end\"");
    assert(strstr(output,"\"status\":4") && !SerialProtocol_IsExporting()); readFailure=false;
    assert(DL_RequestMount()==ST_OK); finishStorage();
    unsigned readsBefore=recordReads;
    readBlocked=true; feed("DUMP 15\n");
    while (recordReads==readsBefore) tick();
    now+=SERIAL_DUMP_TIMEOUT_MS; tick();
    assert(!SerialProtocol_IsExporting() && DL_GetStatus()!=ST_BUSY && DL_RequestReset()==ST_OK);
    readBlocked=false; receiveReply("\"type\":\"end\"");
    assert(strstr(output,"\"status\":3")); finishStorage();
    feed("DUMP 14\n"); while (outputSize<20u) tick(); writeFailure=true; tick();
    assert(!SerialProtocol_IsExporting() && DL_RequestReset()==ST_OK); writeFailure=false;
    receiveReply("\"type\":\"end\""); assert(strstr(output,"\"status\":4")); finishStorage();

    /* Une commande arrive pendant le commit de la session. Le resultat
     * de l'append doit etre consomme avant les lectures d'export. */
    memset(memory,0xFF,sizeof memory); reset();
    DL_Config settings={1,120};
    assert(Session_StartAuto(&settings,1)==ST_OK); Session_Update();
    feed("DUMP 12\n"); while (!strstr(output,"\"type\":\"begin\"")) tick();
    now+=1000u;
    while (!strstr(output,"\"type\":\"end\"") || output[outputSize-1u]!='\n') {
        tick();
        if (SerialProtocol_IsExporting()) assert(starts==1u && DL_GetResetResult()!=ST_BUSY);
    }
    assert(strstr(output,"\"sent\":1,\"count\":1") && Session_GetState()==DL_CLEARING);
    for (unsigned n=0;n<200u && Session_GetCompleted()!=1u;++n) tick();
    Session_Stop(); finishStorage(); Session_Update();
    assert(Session_GetState()==DL_IDLE);

    /* Timeout a travers le debordement du compteur ms. */
    feed("DUMP 13\n"); now=UINT32_MAX-100u;
    while (outputSize<20u) tick();
    blocked=true; now+=SERIAL_DUMP_TIMEOUT_MS; tick();
    assert(!SerialProtocol_IsExporting() && DL_RequestReset()==ST_OK); blocked=false;
    receiveReply("\"type\":\"end\""); finishStorage();
    puts("OK: JSON UART, commandes fragmentees, 120 records, erreurs, verrou de purge et timeout.");
    return 0;
}
