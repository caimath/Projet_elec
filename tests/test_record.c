#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "record.h"

static void verifierRejet(const uint8_t *octets)
{
    MeteoRecord sortie, avant;
    memset(&sortie, 0x5A, sizeof sortie);
    memcpy(&avant, &sortie, sizeof avant);
    assert(Record_Decode(octets, &sortie) == ST_CORRUPT);
    assert(memcmp(&sortie, &avant, sizeof sortie) == 0);
}

int main(void)
{
    Mesure mesure = {849346200UL, {2345, 10132}, {2452, 6520}};
    MeteoRecord record;
    uint8_t octets[RECORD_SIZE];
    uint8_t avant[RECORD_SIZE];
    assert(sizeof(MeteoRecord) == 4u);
    assert(RECORD_SIZE == 4u && DL_CAPACITY == 120u);
    assert(Record_Encode(&mesure, octets) == ST_OK);
    assert(octets[0] == 24u && octets[1] == 65u && octets[2] == 163u && octets[3] == 0u);
    assert(Record_Decode(octets, &record) == ST_OK);
    assert(record.temperature == 24 && record.humidite == 65u);
    assert(Record_PressureHpa(&record) == 1013u);

    for (int32_t valeur = INT16_MIN; valeur <= INT16_MAX; ++valeur) {
        int32_t entier = valeur / 100;
        mesure.sht.temperature = (int16_t)valeur;
        memset(octets, 0x5A, sizeof octets);
        memcpy(avant, octets, sizeof avant);
        if (entier >= -128 && entier <= 127) {
            assert(Record_Encode(&mesure, octets) == ST_OK);
            assert(Record_Decode(octets, &record) == ST_OK);
            assert(record.temperature == entier);
        } else {
            assert(Record_Encode(&mesure, octets) == ST_INVALID);
            assert(memcmp(octets, avant, sizeof octets) == 0);
        }
    }
    mesure.sht.temperature = -525;
    for (uint32_t valeur = 0; valeur <= UINT16_MAX; ++valeur) {
        mesure.sht.humidite = (uint16_t)valeur;
        memset(octets, 0x5A, sizeof octets);
        memcpy(avant, octets, sizeof avant);
        if (valeur <= 10000u) {
            assert(Record_Encode(&mesure, octets) == ST_OK);
            assert(Record_Decode(octets, &record) == ST_OK);
            assert(record.humidite == valeur / 100u);
            assert(record.temperature == -5);
        } else {
            assert(Record_Encode(&mesure, octets) == ST_INVALID);
            assert(memcmp(octets, avant, sizeof octets) == 0);
        }
    }
    mesure.sht.humidite = 10000;
    for (uint32_t valeur = 0; valeur <= UINT16_MAX; ++valeur) {
        uint32_t pression = valeur / 10u;
        mesure.bmp.pression = (uint16_t)valeur;
        memset(octets, 0x5A, sizeof octets);
        memcpy(avant, octets, sizeof avant);
        if (pression >= 850u && pression <= 1105u) {
            assert(Record_Encode(&mesure, octets) == ST_OK);
            assert(Record_Decode(octets, &record) == ST_OK);
            assert(Record_PressureHpa(&record) == pression);
        } else {
            assert(Record_Encode(&mesure, octets) == ST_INVALID);
            assert(memcmp(octets, avant, sizeof octets) == 0);
        }
    }
    for (int erreur = ST_INVALID; erreur <= ST_CORRUPT; ++erreur) {
        assert(Record_EncodeError((Status)erreur, octets) == ST_OK);
        assert(octets[0] == 0u && octets[1] == 0u && octets[2] == 0u);
        assert(Record_Decode(octets, &record) == ST_OK);
        assert(record.erreur == (uint8_t)erreur);
    }
    assert(Record_EncodeError(ST_OK, octets) == ST_INVALID);
    assert(Record_EncodeError(ST_BUSY, octets) == ST_INVALID);
    assert(Record_EncodeError((Status)-1, octets) == ST_INVALID);
    assert(Record_EncodeError(ST_IO, NULL) == ST_INVALID);
    assert(Record_Encode(NULL, octets) == ST_INVALID);
    assert(Record_Encode(&mesure, NULL) == ST_INVALID);
    assert(Record_Decode(NULL, &record) == ST_INVALID);
    assert(Record_Decode(octets, NULL) == ST_INVALID);
    octets[3] = 255u; verifierRejet(octets);
    octets[3] = (uint8_t)ST_BUSY; verifierRejet(octets);
    octets[3] = 0u; octets[1] = 101u; verifierRejet(octets);
    octets[3] = (uint8_t)ST_IO; octets[1] = 0u; octets[0] = 1u; verifierRejet(octets);
    // Sans CRC : une corruption qui reste une valeur valide n'est pas detectee.
    octets[0] = 20u; octets[1] = 50u; octets[2] = 113u; octets[3] = 0u;
    assert(Record_Decode(octets, &record) == ST_OK);
    octets[0] ^= 1u;
    assert(Record_Decode(octets, &record) == ST_OK);
    puts("OK: 4 octets, plages completes 16 bits, erreurs et taille EEPROM.");
    return 0;
}
