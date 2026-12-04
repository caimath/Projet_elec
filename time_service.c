#include "time_service.h"
#include <stddef.h>

static bool estBissextile(uint16_t annee)
{
    return annee % 4u == 0u && (annee % 100u != 0u || annee % 400u == 0u);
}

// Conversion de la date UTC en secondes depuis 2000.
Status Time_ToTimestamp(const DateTime *date, uint32_t *out)
{
    static const uint8_t joursMois[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    uint32_t jours = 0;
    uint8_t maxJour;

    if (date == NULL || out == NULL || date->annee < 2000u ||
        date->annee > 2099u || date->mois < 1u || date->mois > 12u ||
        date->heures > 23u || date->minutes > 59u || date->secondes > 59u)
        return ST_INVALID;

    maxJour = joursMois[date->mois - 1u];
    if (date->mois == 2u && estBissextile(date->annee)) maxJour++;
    if (date->jour < 1u || date->jour > maxJour) return ST_INVALID;

    for (uint16_t annee = 2000; annee < date->annee; annee++)
        jours += estBissextile(annee) ? 366UL : 365UL;
    for (uint8_t mois = 1; mois < date->mois; mois++)
    {
        jours += joursMois[mois - 1u];
        if (mois == 2u && estBissextile(date->annee)) jours++;
    }
    jours += date->jour - 1u;
    *out = jours * 86400UL + (uint32_t)date->heures * 3600UL +
           (uint32_t)date->minutes * 60UL + date->secondes;
    return ST_OK;
}
