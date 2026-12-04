#ifndef STATION_SESSION_H
#define STATION_SESSION_H
#include "types.h"

/* Horloge monotone injectee ; aucune dependance aux registres du PIC. */
void Session_Init(uint32_t (*millis)(void));
Status Session_Start(const DL_Config *config);
void Session_Stop(void); /* Termine l'enregistrement deja engage. */
void Session_Update(void);
DL_State Session_GetState(void);
Status Session_GetResult(void);
uint16_t Session_GetCompleted(void);
uint16_t Session_GetTarget(void);
#endif
