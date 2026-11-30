#ifndef STATION_TYPES_H
#define STATION_TYPES_H

#include <stdint.h>
#include <stdbool.h>

/* Resultat commun des operations susceptibles d'echouer. */
typedef enum
{
    ST_OK = 0,
    ST_BUSY,
    ST_INVALID,
    ST_TIMEOUT,
    ST_IO,
    ST_FULL,
    ST_EMPTY,
    ST_CORRUPT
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

/* Nombre de mesures cible total, pas le nombre a ajouter. */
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
