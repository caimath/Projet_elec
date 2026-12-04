#ifndef STATION_BMP280_H
#define STATION_BMP280_H

#include "types.h"

/* A implementer par le groupe pression : temperature x100, pression hPa x10.
 * GetResult consomme une fois ; ne modifie out que si ST_OK. */
Status BMP280_Init(void);
Status BMP280_StartMeasurement(void);
void BMP280_Update(void);
Status BMP280_GetResult(BMP280_Data *out);

#endif
