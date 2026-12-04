#include "group_sensors.h"
#include "i2c_bus.h"
#include "platform_time.h"
#include "config.h"
#include <stddef.h>
#include <string.h>

/* Reprise des transactions du groupe en etapes cooperatives. Le coordinateur
 * possede l'I2C : aucun LCD ni menu n'appelle les capteurs directement. */
typedef enum { NONE, CLOCK_READ, CLOCK_SET, PRESSURE, HUMIDITY } Owner;
typedef enum { BEGIN_RTC_READ, WAIT_RTC_READ, BEGIN_RTC_SET, WAIT_RTC_SET,
    BEGIN_ID, WAIT_ID, BEGIN_RESET, WAIT_RESET, WAIT_BOOT, BEGIN_CAL, WAIT_CAL,
    BEGIN_CONFIG, WAIT_CONFIG, BEGIN_MEASURE, WAIT_MEASURE, WAIT_CONVERSION,
    BEGIN_STATUS, WAIT_STATUS, BEGIN_RAW, WAIT_RAW,
    BEGIN_SHT, WAIT_SHT_COMMAND, WAIT_SHT_CONVERSION, BEGIN_SHT_READ, WAIT_SHT_READ,
    DONE } Stage;
static Owner owner;
static Stage stage;
static Status result;
static uint8_t command[8], data[24], bmpAddress;
static uint32_t waitStart, conversionStart;
static bool calibrated, alternate;
static GroupBMP_Calibration calibration;
static union { GroupRTC_Data rtc; GroupBMP_Data bmp; GroupSHT_Data sht; } value;

static Status reserve(Owner wanted, Stage first)
{
    if (owner != NONE) return ST_BUSY;
    owner = wanted; stage = first; result = ST_BUSY;
    return ST_OK;
}

static void finish(Status status) { result = status; stage = DONE; }
static Status transaction(void)
{
    Bus_Update();
    return Bus_GetResult();
}

static void begin(uint8_t address, uint8_t txLength, uint8_t rxLength, Stage next)
{
    Status status = Bus_Start(address, command, txLength, data, rxLength);
    if (status == ST_OK) stage = next;
    else if (status != ST_BUSY) finish(status);
}

static bool completed(void)
{
    Status status = transaction();
    if (status == ST_BUSY) return false;
    if (status != ST_OK) { finish(status); return false; }
    return true;
}

Status GroupRTC_Init(void) { return owner == NONE ? ST_OK : ST_BUSY; }
Status GroupSHT_Init(void) { return owner == NONE ? ST_OK : ST_BUSY; }
Status GroupBMP_Init(void)
{
    if (owner != NONE) return ST_BUSY;
    calibrated = false; bmpAddress = BMP280_ADDR7;
    return ST_OK;
}

Status GroupRTC_Start(void) { return reserve(CLOCK_READ, BEGIN_RTC_READ); }
Status GroupRTC_StartSet(const GroupRTC_Data *date)
{
    uint8_t checked[7];
    Status status;
    if (date == NULL) return ST_INVALID;
    status = GroupRTC_Encode(date, checked);
    if (status != ST_OK) return status;
    status = reserve(CLOCK_SET, BEGIN_RTC_SET);
    if (status != ST_OK) return status;
    command[0] = 0; memcpy(command + 1, checked, 7);
    return ST_OK;
}

Status GroupBMP_Start(void)
{
    Status status = reserve(PRESSURE, calibrated ? BEGIN_MEASURE : BEGIN_ID);
    if (status == ST_OK && !calibrated) { alternate = false; bmpAddress = BMP280_ADDR7; }
    return status;
}

Status GroupSHT_Start(void) { return reserve(HUMIDITY, BEGIN_SHT); }

void GroupRTC_Update(void)
{
    if (owner != CLOCK_READ && owner != CLOCK_SET) return;
    switch (stage) {
    case BEGIN_RTC_READ:
        command[0] = 0; begin(RTC_I2C_ADDR7, 1, 7, WAIT_RTC_READ); break;
    case WAIT_RTC_READ:
        if (completed()) finish(GroupRTC_Decode(data, &value.rtc));
        break;
    case BEGIN_RTC_SET: begin(RTC_I2C_ADDR7, 8, 0, WAIT_RTC_SET); break;
    case WAIT_RTC_SET:
        if (completed()) finish(ST_OK);
        break;
    default: break;
    }
}

void GroupBMP_Update(void)
{
    Status status;
    if (owner != PRESSURE) return;
    switch (stage) {
    case BEGIN_ID: command[0] = 0xD0; begin(bmpAddress, 1, 1, WAIT_ID); break;
    case WAIT_ID:
        status = transaction();
        if (status == ST_BUSY) break;
        if (status == ST_OK && data[0] == 0x58u) stage = BEGIN_RESET;
        else if (!alternate && BMP280_ALT_ADDR7 != BMP280_ADDR7) {
            alternate = true; bmpAddress = BMP280_ALT_ADDR7; stage = BEGIN_ID;
        } else finish(status == ST_OK ? ST_CORRUPT : status);
        break;
    case BEGIN_RESET:
        command[0] = 0xE0; command[1] = 0xB6; begin(bmpAddress, 2, 0, WAIT_RESET); break;
    case WAIT_RESET:
        if (completed()) { waitStart = Platform_Millis(); stage = WAIT_BOOT; }
        break;
    case WAIT_BOOT:
        if ((uint32_t)(Platform_Millis() - waitStart) >= 10u) stage = BEGIN_CAL;
        break;
    case BEGIN_CAL: command[0] = 0x88; begin(bmpAddress, 1, 24, WAIT_CAL); break;
    case WAIT_CAL:
        if (!completed()) break;
        GroupBMP_LoadCalibration(data, &calibration);
        if (calibration.p1 == 0u || calibration.p1 == 0xFFFFu) finish(ST_CORRUPT);
        else stage = BEGIN_CONFIG;
        break;
    case BEGIN_CONFIG:
        command[0] = 0xF5; command[1] = 0; begin(bmpAddress, 2, 0, WAIT_CONFIG); break;
    case WAIT_CONFIG:
        if (completed()) { calibrated = true; stage = BEGIN_MEASURE; }
        break;
    case BEGIN_MEASURE:
        command[0] = 0xF4; command[1] = 0x25; begin(bmpAddress, 2, 0, WAIT_MEASURE); break;
    case WAIT_MEASURE:
        if (completed()) { conversionStart = Platform_Millis(); stage = WAIT_CONVERSION; }
        break;
    case WAIT_CONVERSION:
        if ((uint32_t)(Platform_Millis() - conversionStart) >= 10u) stage = BEGIN_STATUS;
        break;
    case BEGIN_STATUS: command[0] = 0xF3; begin(bmpAddress, 1, 1, WAIT_STATUS); break;
    case WAIT_STATUS:
        if (!completed()) break;
        if ((data[0] & 0x09u) == 0u) stage = BEGIN_RAW;
        else if ((uint32_t)(Platform_Millis() - conversionStart) >= SENSOR_TIMEOUT_MS) finish(ST_TIMEOUT);
        else stage = BEGIN_STATUS;
        break;
    case BEGIN_RAW: command[0] = 0xF7; begin(bmpAddress, 1, 6, WAIT_RAW); break;
    case WAIT_RAW:
        if (completed()) finish(GroupBMP_Compensate(&calibration, data, &value.bmp));
        break;
    default: break;
    }
    if (stage == DONE && result != ST_OK) calibrated = false;
}

void GroupSHT_Update(void)
{
    if (owner != HUMIDITY) return;
    switch (stage) {
    case BEGIN_SHT:
        command[0] = 0x24; command[1] = 0; begin(SHT30_ADDR7, 2, 0, WAIT_SHT_COMMAND); break;
    case WAIT_SHT_COMMAND:
        if (completed()) { waitStart = Platform_Millis(); stage = WAIT_SHT_CONVERSION; }
        break;
    case WAIT_SHT_CONVERSION:
        if ((uint32_t)(Platform_Millis() - waitStart) >= 20u) stage = BEGIN_SHT_READ;
        break;
    case BEGIN_SHT_READ: begin(SHT30_ADDR7, 0, 6, WAIT_SHT_READ); break;
    case WAIT_SHT_READ:
        if (completed()) finish(GroupSHT_Decode(data, &value.sht));
        break;
    default: break;
    }
}

static Status consume(Owner expected)
{
    Status status;
    if (owner != expected) return ST_EMPTY;
    if (stage != DONE) return ST_BUSY;
    status = result; owner = NONE;
    return status;
}

Status GroupRTC_GetResult(GroupRTC_Data *out)
{
    Status status;
    if (out == NULL) return ST_INVALID;
    status = consume(CLOCK_READ);
    if (status == ST_OK) *out = value.rtc;
    return status;
}
Status GroupRTC_GetSetResult(void) { return consume(CLOCK_SET); }
Status GroupBMP_GetResult(GroupBMP_Data *out)
{
    Status status;
    if (out == NULL) return ST_INVALID;
    status = consume(PRESSURE);
    if (status == ST_OK) *out = value.bmp;
    return status;
}
Status GroupSHT_GetResult(GroupSHT_Data *out)
{
    Status status;
    if (out == NULL) return ST_INVALID;
    status = consume(HUMIDITY);
    if (status == ST_OK) *out = value.sht;
    return status;
}
