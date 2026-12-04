#ifndef STATION_TYPES_H
#define STATION_TYPES_H

#include <stdint.h>
#include <stdbool.h>

/* Resultat commun ; valeurs stockees dans l'octet erreur, a conserver. */
typedef enum
{
    ST_OK = 0,
    ST_BUSY = 1,
    ST_INVALID = 2,
    ST_TIMEOUT = 3,
    ST_IO = 4,
    ST_FULL = 5,
    ST_EMPTY = 6,
    ST_CORRUPT = 7
} Status;

/* Date civile UTC en valeurs decimales (pas en BCD). */
typedef struct
{
    uint16_t annee;
    uint8_t mois, jour, heures, minutes, secondes;
} DateTime;

/* Temperature en centiemes de degre, pression en dixiemes de hPa. */
typedef struct
{
    int16_t temperature;
    uint16_t pression;
} BMP280_Data;

/* Temperature en centiemes de degre, humidite en centiemes de %. */
typedef struct
{
    int16_t temperature;
    uint16_t humidite;
} SHT30_Data;

/* Timestamp en secondes depuis le 01/01/2000 00:00:00 UTC. */
typedef struct
{
    uint32_t timestamp;
    BMP280_Data bmp;
    SHT30_Data sht;
} Mesure;

/* Stockage compact : 4 octets. Temperature SHT30 en C, humidite en %.
 * Pression codee = hPa - RECORD_PRESSURE_OFFSET_HPA.
 * Si erreur != ST_OK, les trois valeurs ne sont pas exploitables. */
typedef struct
{
    int8_t temperature;
    uint8_t humidite;
    uint8_t pression;
    uint8_t erreur;
} MeteoRecord;

/* Nouvelle session sur journal vide : intervalle et nombre total a enregistrer. */
typedef struct
{
    uint32_t intervalle_s;
    uint16_t nombreMesures;
} DL_Config;

typedef enum
{
    DL_IDLE = 0,
    DL_WAIT,
    DL_ACQUIRE,
    DL_WRITE,
    DL_STOPPING,
    DL_CLEARING,
    DL_FULL,
    DL_ERROR
} DL_State;

#endif
