#include "serial_protocol.h"
#include "uart1.h"
#include "acquisition.h"
#include "datalogger.h"
#include "session.h"
#include "record.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>

typedef enum { READY, WAIT_LOCK, SEND_BEGIN, READ_ITEM, SEND_ITEM, SEND_END, SEND_REPLY } Phase;
static const SerialTransport uart = {UART1_ReadByte, UART1_WriteByte};
static const SerialTransport *io = &uart;
static uint32_t (*clockMs)(void);
static Phase phase;
static char command[32], frame[256];
static uint16_t frameLength, framePosition, requestId, item, sent;
static uint8_t commandLength;
static Status commandError;
static bool exporting, locked, readPending;
static uint32_t began;
static DL_Metadata snapshot;

static void release(void)
{
    if (locked) DL_EndReadout();
    locked = exporting = readPending = false;
}

static void queue(int length, Phase next)
{
    if (length < 0 || (unsigned)length >= sizeof frame) {
        release(); next = SEND_REPLY;
        length = snprintf(frame,sizeof frame,"\n{\"v\":1,\"id\":%u,\"type\":\"error\",\"status\":4}\n",(unsigned)requestId);
    }
    frameLength = (uint16_t)length; framePosition = 0; phase = next;
}

static void end(Status status, bool resync)
{
    if (status != ST_OK) release();
    queue(snprintf(frame,sizeof frame,"%s{\"v\":1,\"id\":%u,\"type\":\"end\",\"status\":%u,\"sent\":%u,\"count\":%u}\n",
        resync ? "\n" : "",(unsigned)requestId,(unsigned)status,(unsigned)sent,(unsigned)snapshot.count),SEND_END);
}

static void error(Status status)
{
    queue(snprintf(frame,sizeof frame,"{\"v\":1,\"id\":%u,\"type\":\"error\",\"status\":%u}\n",
        (unsigned)requestId,(unsigned)status),SEND_REPLY);
}

Status SerialProtocol_InitWithTransport(const SerialTransport *transport, uint32_t (*millis)(void))
{
    if (transport == NULL || transport->read == NULL || transport->write == NULL || millis == NULL) return ST_INVALID;
    release(); io = transport; clockMs = millis; phase = READY;
    commandLength = 0; commandError = ST_OK; frameLength = framePosition = 0;
    return ST_OK;
}

void SerialProtocol_Init(uint32_t (*millis)(void)) { (void)SerialProtocol_InitWithTransport(&uart,millis); }
bool SerialProtocol_IsExporting(void) { return exporting; }

static void execute(bool allowExport)
{
    char *id;
    requestId = 0;
    command[commandLength] = '\0';
    if (commandLength && command[commandLength-1u] == '\r') command[--commandLength] = '\0';
    if (commandError != ST_OK) { error(commandError); return; }
    id = strchr(command,' ');
    if (id != NULL) {
        uint32_t number = 0;
        *id++ = '\0';
        if (*id == '\0') { error(ST_INVALID); return; }
        for (; *id; ++id) {
            if (*id < '0' || *id > '9') { error(ST_INVALID); return; }
            number = number * 10u + (uint8_t)(*id-'0');
            if (number > 65535u) { error(ST_INVALID); return; }
        }
        requestId = (uint16_t)number;
    }
    if (strcmp(command,"LIVE") == 0) {
        Mesure latest;
        Status status = Acquisition_GetLatest(&latest);
        if (status != ST_OK) {
            queue(snprintf(frame,sizeof frame,"{\"v\":1,\"id\":%u,\"type\":\"live\",\"status\":%u}\n",
                (unsigned)requestId,(unsigned)status),SEND_REPLY);
        } else {
            queue(snprintf(frame,sizeof frame,"{\"v\":1,\"id\":%u,\"type\":\"live\",\"status\":0,\"cached\":true,\"timestamp_s2000\":%lu,\"temp_centi_c\":%d,\"humidity_centi_pct\":%u,\"pressure_deci_hpa\":%u,\"bmp_temp_centi_c\":%d}\n",
                (unsigned)requestId,(unsigned long)latest.timestamp,(int)latest.sht.temperature,
                (unsigned)latest.sht.humidite,(unsigned)latest.bmp.pression,(int)latest.bmp.temperature),SEND_REPLY);
        }
    } else if (strcmp(command,"STATUS") == 0) {
        DL_Metadata metadata;
        Status status = DL_GetMetadata(&metadata);
        if (status != ST_OK) { error(status); return; }
        queue(snprintf(frame,sizeof frame,"{\"v\":1,\"id\":%u,\"type\":\"status\",\"status\":0,\"count\":%u,\"capacity\":%u,\"interval_s\":%lu,\"session_state\":%u,\"session_status\":%u,\"storage_status\":%u}\n",
            (unsigned)requestId,(unsigned)metadata.count,(unsigned)DL_GetCapacity(),(unsigned long)metadata.interval_s,
            (unsigned)Session_GetState(),(unsigned)Session_GetResult(),(unsigned)DL_GetStatus()),SEND_REPLY);
    } else if (strcmp(command,"DUMP") == 0) {
        if (!allowExport) { error(ST_BUSY); return; }
        exporting = true; began = clockMs(); sent = item = 0;
        memset(&snapshot,0,sizeof snapshot); phase = WAIT_LOCK;
    } else error(ST_INVALID);
}

void SerialProtocol_Update(bool allowExport)
{
    Status status;
    if (clockMs == NULL) return;
    if (exporting && (uint32_t)(clockMs()-began) >= SERIAL_DUMP_TIMEOUT_MS) end(ST_TIMEOUT,framePosition != 0u);
    if (frameLength != 0u) {
        for (uint8_t n = 0; n < 16u && framePosition < frameLength; ++n) {
            status = io->write((uint8_t)frame[framePosition]);
            if (status == ST_BUSY) return;
            if (status != ST_OK) {
                if (exporting) end(status,framePosition != 0u);
                return;
            }
            ++framePosition;
        }
        if (framePosition != frameLength) return;
        frameLength = framePosition = 0;
        if (phase == SEND_BEGIN) {
            if (snapshot.count == 0u) end(ST_OK,false);
            else phase = READ_ITEM;
        } else if (phase == SEND_ITEM) {
            ++sent;
            if (++item == snapshot.count) end(ST_OK,false);
            else phase = READ_ITEM;
        } else { release(); phase = READY; }
        return;
    }
    if (phase == WAIT_LOCK) {
        if (!allowExport) { end(ST_BUSY,false); return; }
        status = DL_BeginReadout(&snapshot);
        if (status == ST_BUSY) return;
        if (status != ST_OK) { end(status,false); return; }
        locked = true;
        queue(snprintf(frame,sizeof frame,"{\"v\":1,\"id\":%u,\"type\":\"begin\",\"status\":0,\"count\":%u,\"first_timestamp_s2000\":%lu,\"interval_s\":%lu}\n",
            (unsigned)requestId,(unsigned)snapshot.count,(unsigned long)snapshot.first_timestamp,(unsigned long)snapshot.interval_s),SEND_BEGIN);
        return;
    }
    if (phase == READ_ITEM) {
        MeteoRecord record;
        if (!readPending) {
            status = DL_RequestReadIndex(item);
            if (status == ST_BUSY) return;
            if (status != ST_OK) { end(status,false); return; }
            readPending = true; return;
        }
        if (DL_GetStatus() == ST_BUSY) return;
        readPending = false; status = DL_GetRecord(&record);
        if (status != ST_OK) { end(status,false); return; }
        if (record.erreur != ST_OK) {
            queue(snprintf(frame,sizeof frame,"{\"v\":1,\"id\":%u,\"type\":\"record\",\"index\":%u,\"status\":%u,\"temp_centi_c\":null,\"humidity_centi_pct\":null,\"pressure_deci_hpa\":null}\n",
                (unsigned)requestId,(unsigned)item,(unsigned)record.erreur),SEND_ITEM);
        } else {
            queue(snprintf(frame,sizeof frame,"{\"v\":1,\"id\":%u,\"type\":\"record\",\"index\":%u,\"status\":0,\"temp_centi_c\":%d,\"humidity_centi_pct\":%u,\"pressure_deci_hpa\":%u}\n",
                (unsigned)requestId,(unsigned)item,(int)record.temperature*100,
                (unsigned)record.humidite*100u,(unsigned)Record_PressureHpa(&record)*10u),SEND_ITEM);
        }
        return;
    }
    if (phase != READY) return;
    for (uint8_t n = 0; n < 16u; ++n) {
        uint8_t byte;
        status = io->read(&byte);
        if (status == ST_EMPTY || status == ST_BUSY) return;
        if (status != ST_OK) { commandError = ST_IO; commandLength = 0; return; }
        if (byte == '\n') {
            if (commandError != ST_OK || (commandLength && !(commandLength == 1u && command[0] == '\r')))
                execute(allowExport);
            commandLength = 0; commandError = ST_OK;
            return;
        }
        if (commandError != ST_OK) continue;
        if ((byte < 32u && byte != '\r') || byte > 126u || commandLength >= sizeof command-1u) {
            commandError = ST_INVALID; continue;
        }
        command[commandLength++] = (char)byte;
    }
}
