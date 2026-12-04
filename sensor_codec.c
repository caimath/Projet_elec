#include "group_sensors.h"
#include "time_service.h"
#include <stddef.h>
#include <limits.h>

static Status fromBcd(uint8_t value, uint8_t maximum, uint8_t *out)
{
    uint8_t n;
    if ((value & 15u) > 9u || (value >> 4) > 9u) return ST_CORRUPT;
    n = (uint8_t)((value >> 4) * 10u + (value & 15u));
    if (n > maximum) return ST_CORRUPT;
    *out = n;
    return ST_OK;
}

static uint8_t toBcd(uint8_t n) { return (uint8_t)(((n / 10u) << 4) | (n % 10u)); }

Status GroupRTC_ToCentral(const GroupRTC_Data *source, DateTime *out)
{
    DateTime date;
    uint32_t timestamp;
    if (source == NULL || out == NULL) return ST_INVALID;
    if (source->year > 99u || source->day < 1u || source->day > 7u) return ST_CORRUPT;
    date.annee = (uint16_t)(2000u + source->year); date.mois = source->month;
    date.jour = source->date; date.heures = source->hours;
    date.minutes = source->minutes; date.secondes = source->seconds;
    if (Time_ToTimestamp(&date, &timestamp) != ST_OK) return ST_CORRUPT;
    *out = date;
    return ST_OK;
}

Status GroupRTC_Decode(const uint8_t raw[7], GroupRTC_Data *out)
{
    GroupRTC_Data date;
    DateTime checked;
    if (raw == NULL || out == NULL) return ST_INVALID;
    if (raw[0] & 0x80u) return ST_CORRUPT; /* Oscillateur arrete : reglage explicite. */
    if (fromBcd(raw[0], 59, &date.seconds) != ST_OK ||
        fromBcd(raw[1], 59, &date.minutes) != ST_OK ||
        fromBcd((uint8_t)(raw[2] & 0x3Fu), (raw[2] & 0x40u) ? 32u : 23u, &date.hours) != ST_OK ||
        fromBcd(raw[3], 7, &date.day) != ST_OK ||
        fromBcd(raw[4], 31, &date.date) != ST_OK ||
        fromBcd(raw[5], 12, &date.month) != ST_OK ||
        fromBcd(raw[6], 99, &date.year) != ST_OK) return ST_CORRUPT;
    if (raw[2] & 0x40u) {
        uint8_t hour;
        if (fromBcd((uint8_t)(raw[2] & 0x1Fu), 12, &hour) != ST_OK || hour == 0u) return ST_CORRUPT;
        date.hours = (uint8_t)((hour % 12u) + ((raw[2] & 0x20u) ? 12u : 0u));
    }
    if (GroupRTC_ToCentral(&date, &checked) != ST_OK) return ST_CORRUPT;
    *out = date;
    return ST_OK;
}

Status GroupRTC_Encode(const GroupRTC_Data *date, uint8_t raw[7])
{
    DateTime checked;
    if (date == NULL || raw == NULL) return ST_INVALID;
    if (GroupRTC_ToCentral(date, &checked) != ST_OK) return ST_INVALID;
    raw[0] = toBcd(date->seconds); raw[1] = toBcd(date->minutes);
    raw[2] = toBcd(date->hours); raw[3] = date->day;
    raw[4] = toBcd(date->date); raw[5] = toBcd(date->month); raw[6] = toBcd(date->year);
    return ST_OK;
}

static uint8_t crc8(const uint8_t *data)
{
    uint8_t crc = 0xFF;
    for (uint8_t i = 0; i < 2u; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8u; ++bit)
            crc = (uint8_t)((crc & 0x80u) ? ((uint16_t)crc << 1) ^ 0x31u : (uint16_t)crc << 1);
    }
    return crc;
}

Status GroupSHT_Decode(const uint8_t raw[6], GroupSHT_Data *out)
{
    GroupSHT_Data value;
    uint16_t rawT, rawH;
    int32_t temperature;
    if (raw == NULL || out == NULL) return ST_INVALID;
    if (crc8(raw) != raw[2] || crc8(raw + 3) != raw[5]) return ST_CORRUPT;
    rawT = (uint16_t)(((uint16_t)raw[0] << 8) | raw[1]);
    rawH = (uint16_t)(((uint16_t)raw[3] << 8) | raw[4]);
    temperature = (int32_t)(((uint32_t)rawT * 1750UL + 32767UL) / 65535UL) - 450L;
    value.temperature = (int16_t)(temperature < 0 ? -(((-temperature + 2L) / 5L) * 5L) : ((temperature + 2L) / 5L) * 5L);
    value.humidite = (uint8_t)(((uint32_t)rawH * 100UL + 32767UL) / 65535UL);
    *out = value;
    return ST_OK;
}

Status GroupSHT_ToCentral(const GroupSHT_Data *source, SHT30_Data *out)
{
    if (source == NULL || out == NULL) return ST_INVALID;
    if (source->temperature < -450 || source->temperature > 1300 || source->humidite > 100u) return ST_CORRUPT;
    out->temperature = (int16_t)(source->temperature * 10);
    out->humidite = (uint16_t)((uint16_t)source->humidite * 100u);
    return ST_OK;
}

Status GroupBMP_ToCentral(const GroupBMP_Data *source, BMP280_Data *out)
{
    if (source == NULL || out == NULL) return ST_INVALID;
    if (source->temperature > 250u) return ST_CORRUPT;
    out->temperature = (int16_t)((int16_t)source->temperature * 50 - 4000);
    out->pression = (uint16_t)(((uint16_t)source->pression + 850u) * 10u);
    return ST_OK;
}

static uint16_t unsigned16(const uint8_t *p) { return (uint16_t)(((uint16_t)p[1] << 8) | p[0]); }
static int16_t signed16(const uint8_t *p)
{
    uint16_t n = unsigned16(p);
    return (int16_t)(n < 32768u ? (int32_t)n : (int32_t)n - 65536L);
}

void GroupBMP_LoadCalibration(const uint8_t raw[24], GroupBMP_Calibration *out)
{
    out->t1 = unsigned16(raw); out->t2 = signed16(raw + 2); out->t3 = signed16(raw + 4);
    out->p1 = unsigned16(raw + 6); out->p2 = signed16(raw + 8); out->p3 = signed16(raw + 10);
    out->p4 = signed16(raw + 12); out->p5 = signed16(raw + 14); out->p6 = signed16(raw + 16);
    out->p7 = signed16(raw + 18); out->p8 = signed16(raw + 20); out->p9 = signed16(raw + 22);
}

/* Compensation entiere Bosch, puis quantification identique au groupe.
 * Les multiplications remplacent les decalages de valeurs negatives en C. */
Status GroupBMP_Compensate(const GroupBMP_Calibration *c, const uint8_t raw[6], GroupBMP_Data *out)
{
    int32_t adcP, adcT, fine, temperature, encoded;
    int64_t a, b, pressure, delta;
    GroupBMP_Data value;
    if (c == NULL || raw == NULL || out == NULL) return ST_INVALID;
    if (c->p1 == 0u) return ST_CORRUPT;
    adcP = ((int32_t)raw[0] << 12) | ((int32_t)raw[1] << 4) | (raw[2] >> 4);
    adcT = ((int32_t)raw[3] << 12) | ((int32_t)raw[4] << 4) | (raw[5] >> 4);
    if (adcP == 0x80000L || adcT == 0x80000L) return ST_CORRUPT;
    a = (((int64_t)(adcT >> 3) - (int64_t)c->t1 * 2) * c->t2) >> 11;
    delta = (adcT >> 4) - (int32_t)c->t1;
    b = (((delta * delta) >> 12) * c->t3) >> 14;
    fine = (int32_t)(a + b);
    temperature = (fine * 5 + 128) >> 8;
    if (temperature < -4000L || temperature > 8500L) return ST_INVALID;
    value.temperature = (uint8_t)((temperature + 4000L + 25L) / 50L);
    a = (int64_t)fine - 128000L;
    b = a * a * c->p6 + a * c->p5 * 131072LL + (int64_t)c->p4 * 34359738368LL;
    a = ((a * a * c->p3) >> 8) + a * c->p2 * 4096LL;
    a = ((140737488355328LL + a) * c->p1) >> 33;
    if (a == 0) return ST_CORRUPT;
    pressure = (((1048576LL - adcP) * 2147483648LL - b) * 3125LL) / a;
    a = ((int64_t)c->p9 * (pressure >> 13) * (pressure >> 13)) >> 25;
    b = ((int64_t)c->p8 * pressure) >> 19;
    pressure = ((pressure + a + b) >> 8) + (int64_t)c->p7 * 16;
    encoded = (int32_t)((pressure + 12800LL) / 25600LL) - 850;
    if (encoded < 0 || encoded > 255) return ST_INVALID; /* Pas de saturation silencieuse. */
    value.pression = (uint8_t)encoded;
    *out = value;
    return ST_OK;
}
