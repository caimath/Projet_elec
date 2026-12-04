#ifndef STATION_TEST_M93C66_H
#define STATION_TEST_M93C66_H
#include "types.h"
Status EEPROM_Init(void);
Status EEPROM_WriteByte(uint16_t adresse, uint8_t valeur);
Status EEPROM_ReadByte(uint16_t adresse, uint8_t *out);
#endif
