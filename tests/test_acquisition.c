#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "acquisition.h"
#include "time_service.h"

static struct
{
    bool active;
    uint8_t ticks;
    uint8_t delay;
    uint8_t startsBusy;
    unsigned int starts;
    Status startError;
    Status readError;
} source[3];
static Status initError[3];
static DateTime dateSimulee = {2026, 11, 30, 9, 30, 0};
static BMP280_Data pressionSimulee = {-525, 10132};
static SHT30_Data humiditeSimulee = {2452, 6520};
static unsigned int ordre[32];
static unsigned int nombreDemarrages;

static Status initialiser(unsigned int i)
{
    source[i].active = false;
    source[i].ticks = 0;
    source[i].starts = 0;
    return initError[i];
}

static Status demarrer(unsigned int i)
{
    if (source[i].startsBusy != 0u)
    {
        --source[i].startsBusy;
        return ST_BUSY;
    }
    if (source[i].startError != ST_OK) return source[i].startError;
    for (unsigned int j = 0; j < 3u; ++j) assert(!source[j].active);
    assert(nombreDemarrages < 32u);
    ordre[nombreDemarrages++] = i;
    ++source[i].starts;
    source[i].active = true;
    source[i].ticks = 0;
    return ST_OK;
}

static void avancer(unsigned int i)
{
    assert(source[i].active);
    ++source[i].ticks;
}

static Status lire(unsigned int i)
{
    assert(source[i].active);
    if (source[i].ticks < source[i].delay) return ST_BUSY;
    source[i].active = false;
    return source[i].readError;
}

static Status horlogeInit(void) { return initialiser(0); }
static Status pressionInit(void) { return initialiser(1); }
static Status humiditeInit(void) { return initialiser(2); }
static Status horlogeStart(void) { return demarrer(0); }
static Status pressionStart(void) { return demarrer(1); }
static Status humiditeStart(void) { return demarrer(2); }
static void horlogeUpdate(void) { avancer(0); }
static void pressionUpdate(void) { avancer(1); }
static void humiditeUpdate(void) { avancer(2); }

static Status horlogeRead(DateTime *out)
{
    Status statut = lire(0);
    if (statut == ST_OK) *out = dateSimulee;
    return statut;
}
static Status pressionRead(BMP280_Data *out)
{
    Status statut = lire(1);
    if (statut == ST_OK) *out = pressionSimulee;
    return statut;
}
static Status autrePressionRead(BMP280_Data *out)
{
    Status statut = pressionRead(out);
    if (statut == ST_OK) out->temperature = 1234;
    return statut;
}
static Status humiditeRead(SHT30_Data *out)
{
    Status statut = lire(2);
    if (statut == ST_OK) *out = humiditeSimulee;
    return statut;
}

static const Acquisition_Drivers pilotesTest =
{
    {horlogeInit, horlogeStart, horlogeUpdate, horlogeRead},
    {pressionInit, pressionStart, pressionUpdate, pressionRead},
    {humiditeInit, humiditeStart, humiditeUpdate, humiditeRead}
};
static const Acquisition_Drivers autresPilotes =
{
    {horlogeInit, horlogeStart, horlogeUpdate, horlogeRead},
    {pressionInit, pressionStart, pressionUpdate, autrePressionRead},
    {humiditeInit, humiditeStart, humiditeUpdate, humiditeRead}
};

static Status attendre(void)
{
    for (unsigned int i = 0; i < 64u; ++i)
    {
        Acquisition_Update();
        if (Acquisition_GetStatus() != ST_BUSY) return Acquisition_GetStatus();
    }
    assert(!"acquisition ne termine pas");
    return ST_TIMEOUT;
}

int main(void)
{
    Mesure resultat;
    Mesure dernier;
    Mesure garde;
    uint32_t timestamp;
    Acquisition_Drivers invalides = pilotesTest;

    memset(&resultat, 0x5A, sizeof resultat);
    memcpy(&garde, &resultat, sizeof garde);
    assert(Acquisition_Request() == ST_INVALID);
    assert(Acquisition_GetStatus() == ST_INVALID);
    assert(Acquisition_GetResult(&resultat) == ST_INVALID);
    assert(Acquisition_GetLatest(&resultat) == ST_INVALID);
    Acquisition_Update();
    assert(Acquisition_InitWithDrivers(NULL) == ST_INVALID);
    invalides.pressure.read = NULL;
    assert(Acquisition_InitWithDrivers(&invalides) == ST_INVALID);

    source[0].delay = 2;
    source[1].delay = 3;
    source[2].delay = 5;
    assert(Acquisition_InitWithDrivers(&pilotesTest) == ST_OK);
    assert(Acquisition_GetFailureSource() == ACQ_SOURCE_NONE);
    assert(Acquisition_GetLatest(&resultat) == ST_EMPTY);
    assert(Acquisition_GetResult(&resultat) == ST_EMPTY);
    assert(memcmp(&resultat, &garde, sizeof resultat) == 0);
    assert(Acquisition_Start() == ST_OK);
    assert(Acquisition_Request() == ST_BUSY);
    assert(Acquisition_InitWithDrivers(&autresPilotes) == ST_BUSY);
    assert(Acquisition_GetResult(&resultat) == ST_BUSY);
    assert(memcmp(&resultat, &garde, sizeof resultat) == 0);
    assert(attendre() == ST_OK);
    assert(nombreDemarrages == 3u);
    assert(ordre[0] == 0u && ordre[1] == 1u && ordre[2] == 2u);
    assert(Acquisition_InitWithDrivers(&autresPilotes) == ST_BUSY);
    assert(Acquisition_Request() == ST_BUSY);
    assert(Acquisition_GetResult(NULL) == ST_INVALID);
    assert(Acquisition_GetLatest(&dernier) == ST_OK);
    assert(Acquisition_GetLatest(&dernier) == ST_OK);
    assert(Acquisition_GetStatus() == ST_OK); /* le LCD ne consomme rien */
    assert(Acquisition_GetResult(&resultat) == ST_OK);
    assert(Time_ToTimestamp(&dateSimulee, &timestamp) == ST_OK);
    assert(resultat.timestamp == timestamp);
    assert(resultat.bmp.temperature == -525 && resultat.bmp.pression == 10132u);
    assert(resultat.sht.temperature == 2452 && resultat.sht.humidite == 6520u);
    assert(Acquisition_GetResult(&resultat) == ST_EMPTY);

    /* Publication atomique : une erreur ne remplace pas le dernier succes. */
    for (unsigned int i = 0; i < 3u; ++i)
    {
        source[i].readError = ST_TIMEOUT;
        nombreDemarrages = 0;
        assert(Acquisition_Request() == ST_OK);
        assert(attendre() == ST_TIMEOUT);
        assert(Acquisition_GetFailureSource() == (Acquisition_Source)(i + 1u));
        assert(Acquisition_GetLatest(&dernier) == ST_OK);
        assert(dernier.bmp.temperature == -525);
        memcpy(&garde, &resultat, sizeof garde);
        assert(Acquisition_GetResult(&resultat) == ST_TIMEOUT);
        assert(Acquisition_GetFailureSource() == (Acquisition_Source)(i + 1u));
        assert(memcmp(&resultat, &garde, sizeof resultat) == 0);
        assert(Acquisition_GetResult(&resultat) == ST_EMPTY);
        source[i].readError = ST_OK;
    }

    source[1].startError = ST_IO;
    nombreDemarrages = 0;
    assert(Acquisition_Request() == ST_OK);
    assert(attendre() == ST_IO);
    assert(Acquisition_GetFailureSource() == ACQ_SOURCE_PRESSURE);
    assert(Acquisition_GetResult(&resultat) == ST_IO);
    source[1].startError = ST_OK;

    dateSimulee.mois = 13;
    nombreDemarrages = 0;
    assert(Acquisition_Request() == ST_OK);
    assert(attendre() == ST_INVALID);
    assert(Acquisition_GetFailureSource() == ACQ_SOURCE_CLOCK);
    assert(nombreDemarrages == 1u);
    assert(Acquisition_GetResult(&resultat) == ST_INVALID);
    dateSimulee.mois = 11;

    nombreDemarrages = 0;
    source[0].startsBusy = 2;
    assert(Acquisition_Request() == ST_OK);
    assert(attendre() == ST_OK);
    assert(Acquisition_GetResult(&resultat) == ST_OK);
    assert(Acquisition_GetFailureSource() == ACQ_SOURCE_NONE);

    assert(Acquisition_InitWithDrivers(&autresPilotes) == ST_OK);
    assert(Acquisition_GetLatest(&resultat) == ST_EMPTY);
    nombreDemarrages = 0;
    assert(Acquisition_Request() == ST_OK);
    assert(attendre() == ST_OK);
    assert(Acquisition_GetResult(&resultat) == ST_OK);
    assert(resultat.bmp.temperature == 1234);

    initError[1] = ST_IO;
    assert(Acquisition_InitWithDrivers(&pilotesTest) == ST_IO);
    assert(Acquisition_Request() == ST_INVALID);
    Acquisition_Update();
    initError[1] = ST_OK;
    assert(Acquisition_InitWithDrivers(&pilotesTest) == ST_OK);


    puts("OK: pilotes injectes, sequence, cache, erreurs, reprise et reconfiguration.");
    return 0;
}
