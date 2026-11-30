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

/* Format EEPROM v0.2. */
#define EE_SIZE             512u
#define HEADER_SIZE         8u
#define PAYLOAD_SIZE        12u
#define RECORD_SIZE         14u
#define DL_CAPACITY         ((EE_SIZE - HEADER_SIZE) / RECORD_SIZE)
#define DL_FORMAT_VERSION   0x02u
#define DL_COMMIT_MARKER    0xA5u
#define DL_CRC8_POLY        0x07u
#define DL_INTERVAL_MIN_S   1UL
#define DL_INTERVAL_MAX_S   86400UL

/* LCD : deux lignes, seize caracteres par ligne. */
#define LCD_ROWS            2u
#define LCD_COLS            16u

#endif
