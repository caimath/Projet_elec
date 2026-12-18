#ifndef STATION_SESSION_H
#define STATION_SESSION_H
#include "types.h"

/* Horloge monotone injectee ; aucune dependance aux registres du PIC. */
void Session_Init(uint32_t (*millis)(void));
Status Session_Start(const DL_Config *config);
/* Cycle automatique : purge logique verifiee puis nouvelles mesures.
 * Un journal non vide peut reprendre si son intervalle est identique. */
Status Session_StartAuto(const DL_Config *config, uint32_t cycle_s);
void Session_Stop(void); /* Termine l'enregistrement deja engage. */
void Session_Update(void);
DL_State Session_GetState(void);
Status Session_GetResult(void);
uint16_t Session_GetCompleted(void);
uint16_t Session_GetTarget(void);
#endif
