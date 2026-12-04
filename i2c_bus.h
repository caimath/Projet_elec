#ifndef STATION_I2C_BUS_H
#define STATION_I2C_BUS_H
#include "types.h"
void Bus_Init(void);
/* Tampons persistants jusqu'au resultat ; une transaction a la fois. */
Status Bus_Start(uint8_t address, const uint8_t *tx, uint8_t txLength,
                 uint8_t *rx, uint8_t rxLength);
void Bus_Update(void);
Status Bus_GetResult(void); /* Consommation unique. */
bool Bus_IsActive(void);
typedef enum {
    BUS_FAULT_NONE, BUS_FAULT_NACK, BUS_FAULT_COLLISION,
    BUS_FAULT_RX_BUFFER, BUS_FAULT_TX_BUFFER, BUS_FAULT_TIMEOUT
} Bus_Fault;
typedef struct { uint8_t address, cause, reading; } Bus_Diagnostic;
/* Dernier echec physique, observable sans consommer la transaction. */
Status Bus_GetLastError(Bus_Diagnostic *out);
#endif
