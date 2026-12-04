#ifndef STATION_RECORD_H
#define STATION_RECORD_H
#include "types.h"
#include "config.h"

typedef char MeteoRecord_MustHaveFourBytes[(sizeof(MeteoRecord) == 4u) ? 1 : -1];

/* Entiers C/%/hPa, troncature vers zero. Sortie intacte si echec. */
Status Record_Encode(const Mesure *mesure, uint8_t octets[RECORD_SIZE]);
/* Valeurs nulles et code ST_* terminal. ST_OK et ST_BUSY sont refuses. */
Status Record_EncodeError(Status erreur, uint8_t octets[RECORD_SIZE]);
Status Record_Decode(const uint8_t octets[RECORD_SIZE], MeteoRecord *out);
/* Appeler seulement sur un record sans erreur. */
uint16_t Record_PressureHpa(const MeteoRecord *record);
#endif
