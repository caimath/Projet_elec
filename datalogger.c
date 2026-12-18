#include "datalogger.h"
#include "acquisition.h"
#include "m93c66.h"
#include "record.h"
#include <stddef.h>
#include <string.h>

/* Deux entetes alternes : l'ancien reste valide jusqu'au nouveau commit. */
enum { SLOT_SIZE = 16, COMMIT = 15 };
typedef enum {
    IDLE, MOUNT_A, MOUNT_B, START_ACQUIRE, ACQUIRE, INVALIDATE, CHECK_INVALIDATE,
    WRITE_RECORD, CHECK_RECORD, WRITE_HEADER, CHECK_HEADER, WRITE_COMMIT,
    CHECK_COMMIT, READ_RECORD, CLEAR_INVALIDATE, CLEAR_CHECK_INVALIDATE,
    CLEAR_WRITE, CLEAR_CHECK, RESET_INVALIDATE_OLD, RESET_CHECK_OLD
} Step;
typedef enum { MOUNT_ONLY, APPEND, READ_LAST, READ_INDEX, RESET } Operation;
static const DL_Backend hardware = {EE_SIZE, EEPROM_ReadByte, EEPROM_WriteByte};
static const DL_Backend *storage = &hardware;
static Step step;
static Operation operation;
static DL_Metadata metadata, candidate;
static union { Mesure acquisition; MeteoRecord record; } value;
static uint8_t header[SLOT_SIZE], bytes[RECORD_SIZE];
static uint8_t indexByte, activeSlot, sequence, candidateSequence, targetSlot;
static uint16_t readIndex, clearAddress;
static bool mounted, candidateValid, foreignFormat, committedInvalid, writing, readout;
static Status result, clearResult, resetResult;

static uint16_t crc16(const uint8_t *data, uint8_t length)
{
    uint16_t crc = 0xFFFFu;
    for (uint8_t i = 0; i < length; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (uint8_t bit = 0; bit < 8u; ++bit)
            crc = (uint16_t)((crc & 0x8000u) ? ((uint32_t)crc << 1) ^ 0x1021u : (uint32_t)crc << 1);
    }
    return crc;
}

static uint32_t load32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void store32(uint8_t *p, uint32_t n)
{
    for (uint8_t i = 0; i < 4u; ++i) { p[i] = (uint8_t)n; n >>= 8; }
}

uint16_t DL_GetCapacity(void)
{
    uint16_t n = storage->size > HEADER_SIZE ?
        (uint16_t)((storage->size - HEADER_SIZE) / RECORD_SIZE) : 0u;
    return n > 255u ? 255u : n;
}

static void finish(Status status)
{
    step = IDLE; writing = false; result = status;
}

static bool succeeded(Status status)
{
    if (status == ST_OK) return true;
    if (status != ST_BUSY) {
        mounted = false; /* Relecture obligatoire apres un commit ambigu. */
        if (clearResult == ST_BUSY) clearResult = status;
        if (resetResult == ST_BUSY) resetResult = status;
        finish(status);
    }
    return false;
}

static bool verify(uint16_t address, uint8_t expected)
{
    uint8_t actual;
    if (!succeeded(storage->read(address, &actual))) return false;
    return succeeded(actual == expected ? ST_OK : ST_IO);
}

void DL_Init(void)
{
    storage = &hardware; step = IDLE; mounted = false; writing = readout = false;
    memset(&metadata, 0, sizeof metadata);
    result = clearResult = resetResult = ST_EMPTY; operation = MOUNT_ONLY;
}

Status DL_InitWithBackend(const DL_Backend *backend)
{
    if (step != IDLE || readout) return ST_BUSY;
    if (backend == NULL || backend->read == NULL || backend->write == NULL ||
        backend->size < HEADER_SIZE + RECORD_SIZE) return ST_INVALID;
    DL_Init(); storage = backend;
    return ST_OK;
}

static void beginMount(Operation requested)
{
    operation = requested; result = ST_BUSY;
    mounted = false;
    candidateValid = false; foreignFormat = false; committedInvalid = false;
    indexByte = 0; step = MOUNT_A;
}

Status DL_RequestMount(void)
{
    if (step != IDLE || readout) return ST_BUSY;
    beginMount(MOUNT_ONLY);
    return ST_OK;
}

static void afterMount(void)
{
    if (operation == MOUNT_ONLY) { finish(metadata.count ? ST_OK : ST_EMPTY); return; }
    if (operation == APPEND) {
        if (metadata.count >= DL_GetCapacity()) { finish(ST_FULL); return; }
        step = START_ACQUIRE;
    } else {
        if (operation == READ_LAST && metadata.count != 0u) readIndex = metadata.count - 1u;
        if (metadata.count == 0u) { finish(ST_EMPTY); return; }
        if (readIndex >= metadata.count) { finish(ST_INVALID); return; }
        indexByte = 0; step = READ_RECORD;
    }
}

Status DL_RequestRecord(void)
{
    if (step != IDLE || readout) return ST_BUSY;
    if (!mounted) beginMount(APPEND);
    else {
        if (metadata.count >= DL_GetCapacity()) return ST_FULL;
        Status status = Acquisition_Request();
        if (status != ST_OK) return status;
        operation = APPEND; result = ST_BUSY; step = ACQUIRE;
    }
    return ST_OK;
}

static Status requestRead(Operation requested, uint16_t index)
{
    if (step != IDLE) return ST_BUSY;
    readIndex = index;
    if (!mounted) beginMount(requested);
    else { operation = requested; result = ST_BUSY; afterMount(); }
    return ST_OK;
}

Status DL_RequestRead(void) { return requestRead(READ_LAST, 0); }
Status DL_RequestReadIndex(uint16_t index) { return requestRead(READ_INDEX, index); }
Status DL_GetStatus(void) { return result; }
Status DL_GetRecord(MeteoRecord *out)
{
    if (out == NULL) return ST_INVALID;
    if (result == ST_OK && operation != MOUNT_ONLY) *out = value.record;
    return operation == MOUNT_ONLY && result == ST_OK ? ST_EMPTY : result;
}

Status DL_GetMetadata(DL_Metadata *out)
{
    if (out == NULL) return ST_INVALID;
    if (!mounted) return step != IDLE ? ST_BUSY : (result == ST_OK ? ST_EMPTY : result);
    *out = metadata;
    return ST_OK;
}

Status DL_SetInterval(uint32_t seconds)
{
    if (step != IDLE || readout) return ST_BUSY;
    if (!mounted || metadata.count != 0u || seconds > DL_INTERVAL_MAX_S) return ST_INVALID;
    metadata.interval_s = seconds;
    return ST_OK;
}

Status DL_RequestClear(void)
{
    if (readout || clearResult == ST_BUSY || resetResult == ST_BUSY) return ST_BUSY;
    clearResult = result = ST_BUSY; clearAddress = 0;
    /* Finir l'acquisition ou l'append engage avant l'effacement. */
    if (step != ACQUIRE && !writing) step = CLEAR_INVALIDATE;
    return ST_OK;
}

Status DL_GetClearResult(void) { return clearResult; }

static bool validHeader(void)
{
    uint16_t crc = crc16(header, 12);
    return header[0] == 'D' && header[1] == '4' && header[2] == DL_FORMAT_VERSION &&
        header[COMMIT] == DL_COMMIT_MARKER && header[14] == 0u &&
        header[12] == (uint8_t)crc && header[13] == (uint8_t)(crc >> 8) &&
        header[4] <= DL_GetCapacity() &&
        ((uint32_t)header[5] | ((uint32_t)header[6] << 8) | ((uint32_t)header[7] << 16)) <= DL_INTERVAL_MAX_S;
}

static void inspectHeader(uint8_t slot)
{
    if (slot == 0u && ((header[0] == 'M' && header[1] == '4') ||
        (header[0] == 'D' && header[1] == 'L'))) foreignFormat = true;
    if (!validHeader()) {
        if (header[COMMIT] == DL_COMMIT_MARKER) committedInvalid = true;
        return;
    }
    if (candidateValid && (uint8_t)(header[3] - candidateSequence) >= 128u) return;
    candidateValid = true; activeSlot = slot; candidateSequence = header[3];
    candidate.count = header[4];
    candidate.interval_s = (uint32_t)header[5] | ((uint32_t)header[6] << 8) | ((uint32_t)header[7] << 16);
    candidate.first_timestamp = load32(header + 8);
}

static void prepareHeader(bool empty)
{
    uint16_t crc;
    memset(header, 0, sizeof header);
    header[0] = 'D'; header[1] = '4'; header[2] = DL_FORMAT_VERSION;
    header[3] = (uint8_t)(sequence + 1u);
    if (!empty) {
        header[4] = (uint8_t)(metadata.count + 1u);
        header[5] = (uint8_t)metadata.interval_s;
        header[6] = (uint8_t)(metadata.interval_s >> 8);
        header[7] = (uint8_t)(metadata.interval_s >> 16);
        store32(header + 8, metadata.first_timestamp);
    }
    crc = crc16(header, 12); header[12] = (uint8_t)crc; header[13] = (uint8_t)(crc >> 8);
    targetSlot = activeSlot ^ 1u;
}

Status DL_RequestReset(void)
{
    if (step != IDLE || readout) return ST_BUSY;
    if (!mounted) return ST_INVALID;
    operation = RESET; resetResult = result = ST_BUSY;
    prepareHeader(true); writing = true; step = INVALIDATE;
    return ST_OK;
}

Status DL_GetResetResult(void) { return resetResult; }

Status DL_BeginReadout(DL_Metadata *out)
{
    if (out == NULL) return ST_INVALID;
    if (step != IDLE || readout) return ST_BUSY;
    if (!mounted) return ST_INVALID;
    *out = metadata; readout = true;
    return ST_OK;
}

void DL_EndReadout(void)
{
    if (!readout) return;
    /* Les callbacks BUSY ne retiennent aucun pointeur et n'ont rien fait :
     * une lecture indexee peut donc etre abandonnee a une frontiere d'acces. */
    if (step == READ_RECORD) finish(ST_EMPTY);
    readout = false;
}

void DL_Update(void)
{
    uint8_t byte;
    Status status;
    uint16_t base = (uint16_t)targetSlot * SLOT_SIZE;
    uint16_t recordAddress = (uint16_t)(HEADER_SIZE + metadata.count * RECORD_SIZE);
    switch (step) {
    case IDLE: break;
    case MOUNT_A: case MOUNT_B:
        if (!succeeded(storage->read((uint16_t)((step == MOUNT_A ? 0u : SLOT_SIZE) + indexByte), &byte))) break;
        header[indexByte] = byte;
        if (++indexByte != SLOT_SIZE) break;
        inspectHeader(step == MOUNT_A ? 0u : 1u); indexByte = 0;
        if (step == MOUNT_A) { step = MOUNT_B; break; }
        if (foreignFormat) { finish(ST_INVALID); break; }
        if (candidateValid) { metadata = candidate; sequence = candidateSequence; }
        else {
            if (committedInvalid) { finish(ST_CORRUPT); break; }
            memset(&metadata, 0, sizeof metadata); sequence = 0; activeSlot = 1u;
        }
        mounted = true; afterMount();
        break;
    case START_ACQUIRE:
        status = Acquisition_Request();
        if (status == ST_OK) step = ACQUIRE;
        else if (status != ST_BUSY) finish(status);
        break;
    case ACQUIRE:
        status = Acquisition_GetResult(&value.acquisition);
        if (status == ST_BUSY) break;
        if (clearResult == ST_BUSY) { step = CLEAR_INVALIDATE; break; }
        if (status == ST_OK) {
            if (metadata.count == 0u) metadata.first_timestamp = value.acquisition.timestamp;
            status = Record_Encode(&value.acquisition, bytes);
        }
        if (status != ST_OK) status = Record_EncodeError(status, bytes);
        if (!succeeded(status)) break;
        prepareHeader(false); writing = true; step = INVALIDATE;
        break;
    case INVALIDATE:
        if (succeeded(storage->write((uint16_t)(base + COMMIT), 0))) step = CHECK_INVALIDATE;
        break;
    case CHECK_INVALIDATE:
        if (verify((uint16_t)(base + COMMIT), 0)) {
            indexByte = 0; step = operation == RESET ? WRITE_HEADER : WRITE_RECORD;
        }
        break;
    case WRITE_RECORD:
        if (succeeded(storage->write((uint16_t)(recordAddress + indexByte), bytes[indexByte])) && ++indexByte == RECORD_SIZE) {
            indexByte = 0; step = CHECK_RECORD;
        }
        break;
    case CHECK_RECORD:
        if (verify((uint16_t)(recordAddress + indexByte), bytes[indexByte]) && ++indexByte == RECORD_SIZE) {
            indexByte = 0; step = WRITE_HEADER;
        }
        break;
    case WRITE_HEADER:
        if (succeeded(storage->write((uint16_t)(base + indexByte), header[indexByte]))) step = CHECK_HEADER;
        break;
    case CHECK_HEADER:
        if (verify((uint16_t)(base + indexByte), header[indexByte]))
            step = ++indexByte == COMMIT ? WRITE_COMMIT : WRITE_HEADER;
        break;
    case WRITE_COMMIT:
        if (succeeded(storage->write((uint16_t)(base + COMMIT), DL_COMMIT_MARKER))) step = CHECK_COMMIT;
        break;
    case CHECK_COMMIT:
        if (!verify((uint16_t)(base + COMMIT), DL_COMMIT_MARKER)) break;
        if (operation == RESET) {
            memset(&metadata, 0, sizeof metadata); ++sequence; activeSlot = targetSlot;
            step = RESET_INVALIDATE_OLD;
            break;
        }
        ++metadata.count; ++sequence; activeSlot = targetSlot;
        if (!succeeded(Record_Decode(bytes, &value.record))) break;
        if (clearResult == ST_BUSY) { writing = false; step = CLEAR_INVALIDATE; }
        else finish(ST_OK);
        break;
    case READ_RECORD:
        if (!succeeded(storage->read((uint16_t)(HEADER_SIZE + readIndex * RECORD_SIZE + indexByte), &byte))) break;
        bytes[indexByte] = byte;
        if (++indexByte == RECORD_SIZE && succeeded(Record_Decode(bytes, &value.record))) finish(ST_OK);
        break;
    case RESET_INVALIDATE_OLD:
        /* Le journal vide est commis avant de retirer l'ancien entete.
         * Aucun ancien count ne doit ressusciter apres reutilisation des records. */
        if (succeeded(storage->write((uint16_t)((activeSlot ^ 1u) * SLOT_SIZE + COMMIT), 0)))
            step = RESET_CHECK_OLD;
        break;
    case RESET_CHECK_OLD:
        if (verify((uint16_t)((activeSlot ^ 1u) * SLOT_SIZE + COMMIT), 0)) {
            finish(ST_EMPTY); resetResult = ST_OK;
        }
        break;
    case CLEAR_INVALIDATE:
        if (succeeded(storage->write((uint16_t)(clearAddress * SLOT_SIZE + COMMIT), 0))) step = CLEAR_CHECK_INVALIDATE;
        break;
    case CLEAR_CHECK_INVALIDATE:
        if (!verify((uint16_t)(clearAddress * SLOT_SIZE + COMMIT), 0)) break;
        if (++clearAddress == 2u) { clearAddress = 0; step = CLEAR_WRITE; }
        else step = CLEAR_INVALIDATE;
        break;
    case CLEAR_WRITE:
        if (succeeded(storage->write(clearAddress, 0xFFu))) step = CLEAR_CHECK;
        break;
    case CLEAR_CHECK:
        if (!verify(clearAddress, 0xFFu)) break;
        if (++clearAddress == storage->size) {
            memset(&metadata, 0, sizeof metadata); mounted = true; sequence = 0; activeSlot = 1;
            finish(ST_EMPTY); clearResult = ST_OK;
        } else step = CLEAR_WRITE;
        break;
    }
}

