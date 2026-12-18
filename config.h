#ifndef STATION_CONFIG_H
#define STATION_CONFIG_H

/* Configuration commune : modification par les coordinateurs. */
#define _XTAL_FREQ          64000000UL
#define UART_BAUD_RATE      9600UL
#define UART_BRG_VALUE      1666u
#define UART_PORT_PC        1u
#define UART_PORT_BT        2u

/* Adresses I2C publiques sur 7 bits. */
#define RTC_I2C_ADDR7       0x68u
/* BMP280, SHT30 et I2C2CLK : a confirmer sur la carte. */

/* Format EEPROM compact v0.4 : deux entetes de 16 octets + records de 4. */
#define EE_SIZE             512u
#define HEADER_SIZE         32u
#define PAYLOAD_SIZE         3u
#define RECORD_SIZE          4u
#define DL_CAPACITY         ((EE_SIZE - HEADER_SIZE) / RECORD_SIZE)
#define DL_FORMAT_VERSION   0x04u
#define DL_COMMIT_MARKER    0xA5u
#define RECORD_PRESSURE_OFFSET_HPA 850u
#define RECORD_PRESSURE_MAX_HPA    (RECORD_PRESSURE_OFFSET_HPA + 255u)
#define DL_INTERVAL_MIN_S   1UL
#define DL_INTERVAL_MAX_S   86400UL
#define DL_DEFAULT_INTERVAL_S 60UL
#define DL_DEFAULT_CYCLE_S  7200UL
#define DL_CYCLE_MIN_S      1UL
#define DL_CYCLE_MAX_S      86400UL

/* LCD : deux lignes, seize caracteres par ligne. */
#define LCD_ROWS            2u
#define LCD_COLS            16u

/* Delais physiques mesures par Timer0. */
#define I2C_TIMEOUT_MS      50UL
#define SENSOR_TIMEOUT_MS   100UL
#define BMP280_ADDR7        0x76u
#define BMP280_ALT_ADDR7    0x77u
#define SHT30_ADDR7         0x44u

#endif
