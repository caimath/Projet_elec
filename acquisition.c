#include "acquisition.h"
#include "time_service.h"
#include <stddef.h>

// Acquisition sequentielle pour partager le bus I2C.
typedef enum
{
    ACQ_IDLE,
    ACQ_START_RTC, ACQ_WAIT_RTC,
    ACQ_START_BMP, ACQ_WAIT_BMP,
    ACQ_START_SHT, ACQ_WAIT_SHT,
    ACQ_READY, ACQ_ERROR
} AcquisitionState;

static AcquisitionState etat = ACQ_IDLE;
static Mesure mesureEnCours;
static Mesure derniereMesure;
static bool cacheValide = false;
static Status erreur = ST_OK;
static Acquisition_Source failureSource = ACQ_SOURCE_NONE;
// Un seul pointeur ; la table de fonctions n'est pas copiee en RAM.
static const Acquisition_Drivers *pilotes = NULL;

static bool pilotesValides(const Acquisition_Drivers *drivers)
{
    return drivers != NULL &&
        drivers->clock.init != NULL && drivers->clock.start != NULL &&
        drivers->clock.update != NULL && drivers->clock.read != NULL &&
        drivers->pressure.init != NULL && drivers->pressure.start != NULL &&
        drivers->pressure.update != NULL && drivers->pressure.read != NULL &&
        drivers->humidity.init != NULL && drivers->humidity.start != NULL &&
        drivers->humidity.update != NULL && drivers->humidity.read != NULL;
}

Status Acquisition_InitWithDrivers(const Acquisition_Drivers *drivers)
{
    Status statut;
    if (!pilotesValides(drivers)) return ST_INVALID;
    if (etat != ACQ_IDLE) return ST_BUSY;

    pilotes = NULL;
    cacheValide = false;
    erreur = ST_OK;
    failureSource = ACQ_SOURCE_CLOCK;
    statut = drivers->clock.init();
    if (statut != ST_OK) return statut;
    failureSource = ACQ_SOURCE_PRESSURE;
    statut = drivers->pressure.init();
    if (statut != ST_OK) return statut;
    failureSource = ACQ_SOURCE_HUMIDITY;
    statut = drivers->humidity.init();
    if (statut != ST_OK) return statut;
    failureSource = ACQ_SOURCE_NONE;
    pilotes = drivers;
    return ST_OK;
}

Status Acquisition_Request(void)
{
    if (pilotes == NULL) return ST_INVALID;
    if (etat != ACQ_IDLE) return ST_BUSY;
    erreur = ST_OK;
    etat = ACQ_START_RTC;
    return ST_OK;
}

Status Acquisition_Start(void)
{
    return Acquisition_Request();
}

static void signalerErreur(Status statut)
{
    switch(etat) {
    case ACQ_START_RTC: case ACQ_WAIT_RTC: failureSource=ACQ_SOURCE_CLOCK; break;
    case ACQ_START_BMP: case ACQ_WAIT_BMP: failureSource=ACQ_SOURCE_PRESSURE; break;
    case ACQ_START_SHT: case ACQ_WAIT_SHT: failureSource=ACQ_SOURCE_HUMIDITY; break;
    default: failureSource=ACQ_SOURCE_NONE; break;
    }
    erreur = statut;
    etat = ACQ_ERROR;
}

// Appeler une fois par passage dans la boucle principale.
void Acquisition_Update(void)
{
    Status statut;
    DateTime date;

    if (pilotes == NULL) return;

    switch (etat)
    {
        case ACQ_START_RTC:
            statut = pilotes->clock.start();
            if (statut == ST_OK) etat = ACQ_WAIT_RTC;
            else if (statut != ST_BUSY) signalerErreur(statut);
            break;

        case ACQ_WAIT_RTC:
            pilotes->clock.update();
            statut = pilotes->clock.read(&date);
            if (statut == ST_OK)
            {
                // Dater la mesure au debut de l'acquisition.
                statut = Time_ToTimestamp(&date, &mesureEnCours.timestamp);
                if (statut == ST_OK) etat = ACQ_START_BMP;
                else signalerErreur(statut);
            }
            else if (statut != ST_BUSY) signalerErreur(statut);
            break;

        case ACQ_START_BMP:
            statut = pilotes->pressure.start();
            if (statut == ST_OK) etat = ACQ_WAIT_BMP;
            else if (statut != ST_BUSY) signalerErreur(statut);
            break;

        case ACQ_WAIT_BMP:
            pilotes->pressure.update();
            statut = pilotes->pressure.read(&mesureEnCours.bmp);
            if (statut == ST_OK) etat = ACQ_START_SHT;
            else if (statut != ST_BUSY) signalerErreur(statut);
            break;

        case ACQ_START_SHT:
            statut = pilotes->humidity.start();
            if (statut == ST_OK) etat = ACQ_WAIT_SHT;
            else if (statut != ST_BUSY) signalerErreur(statut);
            break;

        case ACQ_WAIT_SHT:
            pilotes->humidity.update();
            statut = pilotes->humidity.read(&mesureEnCours.sht);
            if (statut == ST_OK)
            {
                // Publier uniquement une mesure complete.
                derniereMesure = mesureEnCours;
                cacheValide = true;
                failureSource = ACQ_SOURCE_NONE;
                etat = ACQ_READY;
            }
            else if (statut != ST_BUSY) signalerErreur(statut);
            break;

        default:
            break;
    }
}

Status Acquisition_GetStatus(void)
{
    if (pilotes == NULL) return ST_INVALID;
    if (etat == ACQ_IDLE) return ST_EMPTY;
    if (etat == ACQ_ERROR) return erreur;
    if (etat == ACQ_READY) return ST_OK;
    return ST_BUSY;
}

Status Acquisition_GetResult(Mesure *out)
{
    if (out == NULL || pilotes == NULL) return ST_INVALID;
    if (etat == ACQ_IDLE) return ST_EMPTY;
    if (etat == ACQ_ERROR)
    {
        etat = ACQ_IDLE;
        return erreur;
    }
    if (etat != ACQ_READY) return ST_BUSY;

    *out = mesureEnCours;
    etat = ACQ_IDLE;
    return ST_OK;
}

Status Acquisition_GetLatest(Mesure *out)
{
    if (out == NULL || pilotes == NULL) return ST_INVALID;
    if (!cacheValide) return ST_EMPTY;
    *out = derniereMesure;
    return ST_OK;
}

Acquisition_Source Acquisition_GetFailureSource(void) { return failureSource; }
