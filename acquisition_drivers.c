#include "acquisition.h"
#include "ds1307.h"
#include "bmp280.h"
#include "sht30.h"
#include "group_sensors.h"
#include "time_service.h"
#include <stddef.h>

/* Seul cet adaptateur traduit les formats du groupe vers le contrat central. */
static DateTime latestClock;
static bool clockValid;

Status RTC_Init(void) { clockValid = false; return GroupRTC_Init(); }
Status RTC_StartRead(void) { return GroupRTC_Start(); }
void RTC_Update(void) { GroupRTC_Update(); }
Status RTC_GetResult(DateTime *out)
{
    GroupRTC_Data raw;
    Status status;
    if (out == NULL) return ST_INVALID;
    status = GroupRTC_GetResult(&raw);
    if (status == ST_OK) {
        status = GroupRTC_ToCentral(&raw, out);
        if (status == ST_OK) { latestClock = *out; clockValid = true; }
    }
    return status;
}
Status RTC_GetLatest(DateTime *out)
{
    if (out == NULL) return ST_INVALID;
    if (!clockValid) return ST_EMPTY;
    *out = latestClock;
    return ST_OK;
}
Status RTC_Read(DateTime *out) { return RTC_GetResult(out); }
Status RTC_GetTimestamp(uint32_t *out)
{
    DateTime date;
    Status status;
    if (out == NULL) return ST_INVALID;
    status = RTC_GetLatest(&date);
    return status == ST_OK ? Time_ToTimestamp(&date, out) : status;
}
Status RTC_Set(const DateTime *date)
{
    uint32_t timestamp;
    GroupRTC_Data nativeDate;
    if (Time_ToTimestamp(date, &timestamp) != ST_OK) return ST_INVALID;
    nativeDate.seconds = date->secondes; nativeDate.minutes = date->minutes;
    nativeDate.hours = date->heures; nativeDate.date = date->jour;
    nativeDate.month = date->mois; nativeDate.year = (uint8_t)(date->annee - 2000u);
    /* 01/01/2000 etait un samedi ; convention lundi=1. */
    nativeDate.day = (uint8_t)(((timestamp / 86400UL + 5u) % 7u) + 1u);
    return GroupRTC_StartSet(&nativeDate);
}
Status RTC_GetSetResult(void)
{
    Status status = GroupRTC_GetSetResult();
    if (status == ST_OK) clockValid = false;
    return status;
}

Status BMP280_Init(void) { return GroupBMP_Init(); }
Status BMP280_StartMeasurement(void) { return GroupBMP_Start(); }
void BMP280_Update(void) { GroupBMP_Update(); }
Status BMP280_GetResult(BMP280_Data *out)
{
    GroupBMP_Data raw;
    Status status;
    if (out == NULL) return ST_INVALID;
    status = GroupBMP_GetResult(&raw);
    return status == ST_OK ? GroupBMP_ToCentral(&raw, out) : status;
}
Status SHT30_Init(void) { return GroupSHT_Init(); }
Status SHT30_StartMeasurement(void) { return GroupSHT_Start(); }
void SHT30_Update(void) { GroupSHT_Update(); }
Status SHT30_GetResult(SHT30_Data *out)
{
    GroupSHT_Data raw;
    Status status;
    if (out == NULL) return ST_INVALID;
    status = GroupSHT_GetResult(&raw);
    return status == ST_OK ? GroupSHT_ToCentral(&raw, out) : status;
}

static const Acquisition_Drivers drivers = {
    {RTC_Init, RTC_StartRead, RTC_Update, RTC_GetResult},
    {BMP280_Init, BMP280_StartMeasurement, BMP280_Update, BMP280_GetResult},
    {SHT30_Init, SHT30_StartMeasurement, SHT30_Update, SHT30_GetResult}
};
Status Acquisition_Init(void) { return Acquisition_InitWithDrivers(&drivers); }
