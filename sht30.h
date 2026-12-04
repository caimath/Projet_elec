#ifndef STATION_SHT30_H
#define STATION_SHT30_H

#include "types.h"

/* A implementer par le groupe humidite : temperature x100, humidite % x100.
 * GetResult consomme une fois ; ne modifie out que si ST_OK. */
Status SHT30_Init(void);
Status SHT30_StartMeasurement(void);
void SHT30_Update(void);
Status SHT30_GetResult(SHT30_Data *out);

#endif
