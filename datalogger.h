#ifndef STATION_DATALOGGER_H
#define STATION_DATALOGGER_H

#include "types.h"

/* Table statique injectable, valide pendant toute l'utilisation.
 * ST_BUSY = operation non effectuee : le meme acces sera retente.
 * Les callbacks sont courts et ne conservent pas le pointeur out. */
typedef struct {
    uint16_t size;
    Status (*read)(uint16_t address, uint8_t *out);
    Status (*write)(uint16_t address, uint8_t value);
} DL_Backend;

typedef struct {
    uint32_t first_timestamp;
    uint32_t interval_s;
    uint16_t count;
} DL_Metadata;

/* Initialisation RAM uniquement. Aucun acces EEPROM. */
void DL_Init(void);
Status DL_InitWithBackend(const DL_Backend *backend);
Status DL_RequestMount(void);
Status DL_RequestRecord(void);
Status DL_RequestRead(void);
Status DL_RequestReadIndex(uint16_t index);
Status DL_GetStatus(void);
Status DL_GetMetadata(DL_Metadata *out);
uint16_t DL_GetCapacity(void);
Status DL_SetInterval(uint32_t seconds);
/* Dernier resultat du stockage. Copie uniquement sur ST_OK. */
Status DL_GetRecord(MeteoRecord *out);

Status DL_RequestClear(void);
/* Journal vide durable, sans effacer les anciens octets de mesures.
 * Service monte et au repos ; les nouveaux records remplaceront les anciens. */
Status DL_RequestReset(void);
Status DL_GetResetResult(void);
/* Fige le journal pendant un export, sans copie de tous les records en RAM.
 * Les lectures indexees restent disponibles ; les mutations retournent BUSY. */
Status DL_BeginReadout(DL_Metadata *out);
void DL_EndReadout(void);
/* Appeler apres Acquisition_Update(), au plus une operation EEPROM. */
void DL_Update(void);
/* Statut conserve jusqu'a la demande Clear suivante ; ST_EMPTY au demarrage. */
Status DL_GetClearResult(void);

#endif
