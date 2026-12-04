#ifndef STATION_ACQUISITION_H
#define STATION_ACQUISITION_H

#include "types.h"

// Un pilote traduit son materiel vers les types et unites du contrat commun.
// start : ST_OK = accepte ; read : ST_BUSY = revenir a un prochain passage.
// Une erreur terminale de read doit etre consommee et laisser le pilote reutilisable.
typedef struct
{
    Status (*init)(void);
    Status (*start)(void);
    void (*update)(void);
    Status (*read)(DateTime *out);
} Acquisition_ClockDriver;

typedef struct
{
    Status (*init)(void);
    Status (*start)(void);
    void (*update)(void);
    Status (*read)(BMP280_Data *out);
} Acquisition_PressureDriver;

typedef struct
{
    Status (*init)(void);
    Status (*start)(void);
    void (*update)(void);
    Status (*read)(SHT30_Data *out);
} Acquisition_HumidityDriver;

typedef struct
{
    Acquisition_ClockDriver clock;
    Acquisition_PressureDriver pressure;
    Acquisition_HumidityDriver humidity;
} Acquisition_Drivers;

// Branchement des API reelles des groupes (implementations a fournir).
Status Acquisition_Init(void);
// Injection de pilotes : table static/const valide pendant toute l'utilisation.
// Reconfiguration refusee tant qu'un resultat ou une operation est en cours.
Status Acquisition_InitWithDrivers(const Acquisition_Drivers *drivers);
// Initialisation et demande d'un nouvel echantillon complet.
Status Acquisition_Request(void);
// Alias pour les groupes qui utilisent le nom Start.
Status Acquisition_Start(void);
void Acquisition_Update(void);
// Sans consommation : ST_EMPTY au repos, ST_BUSY en cours, ST_OK si resultat pret.
// Une erreur terminale reste visible jusqu'a GetResult ; ST_INVALID avant Init.
Status Acquisition_GetStatus(void);
// Resultat d'une demande, consomme une seule fois.
Status Acquisition_GetResult(Mesure *out);
// Derniere mesure valide, lecture sans consommation.
Status Acquisition_GetLatest(Mesure *out);

/* Diagnostic du dernier echec, conserve apres consommation et pendant
 * la demande suivante ; efface au prochain succes ou a l'initialisation. */
typedef enum {
    ACQ_SOURCE_NONE, ACQ_SOURCE_CLOCK, ACQ_SOURCE_PRESSURE, ACQ_SOURCE_HUMIDITY
} Acquisition_Source;
Acquisition_Source Acquisition_GetFailureSource(void);

#endif
