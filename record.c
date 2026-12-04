#include "record.h"
#include <stddef.h>

Status Record_Encode(const Mesure *mesure, uint8_t octets[RECORD_SIZE])
{
    int16_t temperature;
    uint16_t pression;
    if (mesure == NULL || octets == NULL) return ST_INVALID;
    temperature = (int16_t)(mesure->sht.temperature / 100);
    pression = (uint16_t)(mesure->bmp.pression / 10u);
    if (temperature < -128 || temperature > 127 ||
        mesure->sht.humidite > 10000u ||
        pression < RECORD_PRESSURE_OFFSET_HPA || pression > RECORD_PRESSURE_MAX_HPA)
        return ST_INVALID;

    octets[0] = (uint8_t)temperature;
    octets[1] = (uint8_t)(mesure->sht.humidite / 100u);
    octets[2] = (uint8_t)(pression - RECORD_PRESSURE_OFFSET_HPA);
    octets[3] = (uint8_t)ST_OK;
    return ST_OK;
}

Status Record_EncodeError(Status erreur, uint8_t octets[RECORD_SIZE])
{
    if (octets == NULL || erreur <= ST_BUSY || erreur > ST_CORRUPT) return ST_INVALID;
    octets[0] = 0;
    octets[1] = 0;
    octets[2] = 0;
    octets[3] = (uint8_t)erreur;
    return ST_OK;
}

Status Record_Decode(const uint8_t octets[RECORD_SIZE], MeteoRecord *out)
{
    if (octets == NULL || out == NULL) return ST_INVALID;
    if (octets[3] == (uint8_t)ST_BUSY || octets[3] > (uint8_t)ST_CORRUPT)
        return ST_CORRUPT;
    if (octets[3] == (uint8_t)ST_OK)
    {
        if (octets[1] > 100u) return ST_CORRUPT;
    }
    else if (octets[0] != 0u || octets[1] != 0u || octets[2] != 0u)
        return ST_CORRUPT;

    out->temperature = octets[0] < 128u ? (int8_t)octets[0] :
        (int8_t)((int16_t)octets[0] - 256);
    out->humidite = octets[1];
    out->pression = octets[2];
    out->erreur = octets[3];
    return ST_OK;
}

uint16_t Record_PressureHpa(const MeteoRecord *record)
{
    return (uint16_t)(RECORD_PRESSURE_OFFSET_HPA + record->pression);
}
