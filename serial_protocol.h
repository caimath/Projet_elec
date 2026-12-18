#ifndef STATION_SERIAL_PROTOCOL_H
#define STATION_SERIAL_PROTOCOL_H
#include "types.h"

#define SERIAL_PROTOCOL_VERSION 1u
#define SERIAL_DUMP_TIMEOUT_MS 180000UL
typedef struct {
    Status (*read)(uint8_t *out);
    Status (*write)(uint8_t byte);
} SerialTransport;

void SerialProtocol_Init(uint32_t (*millis)(void));
Status SerialProtocol_InitWithTransport(const SerialTransport *transport, uint32_t (*millis)(void));
/* Apres DL_Update et avant Session_Update. false interdit un nouvel export
 * pendant une operation du menu ; LIVE et STATUS restent disponibles. */
void SerialProtocol_Update(bool allowExport);
bool SerialProtocol_IsExporting(void);
#endif
