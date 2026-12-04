#ifndef STATION_DS1307_H
#define STATION_DS1307_H

#include "types.h"

/* A implementer par le groupe RTC. Date UTC decimale ; appels courts.
 * Les lectures async appartiennent a Acquisition ; arbitrer Read/Set avec elle. */
Status RTC_Init(void);
Status RTC_StartRead(void);
void RTC_Update(void);
Status RTC_GetResult(DateTime *out);
Status RTC_Read(DateTime *out);
Status RTC_Set(const DateTime *date);
Status RTC_GetTimestamp(uint32_t *out);
Status RTC_GetLatest(DateTime *out);
/* Set accepte une demande ; Update/GetSetResult la terminent. */
Status RTC_GetSetResult(void);

#endif
