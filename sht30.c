/*
 * File: sht30.c
 * PIC18F26K83 + SHT30 + LCD 16x2
 * Communication I2C logicielle sur RB1 (SCL) et RB2 (SDA)
 * Affichage : ligne 1 = temperature, ligne 2 = humidite relative
 */

// ================= CONFIGURATION PIC =================

// CONFIG1L
#pragma config FEXTOSC = OFF
#pragma config RSTOSC = HFINTOSC_64MHZ

// CONFIG1H
#pragma config CLKOUTEN = OFF
#pragma config PR1WAY = OFF
#pragma config CSWEN = ON
#pragma config FCMEN = ON

// CONFIG2L
#pragma config MCLRE = EXTMCLR
#pragma config PWRTS = PWRT_OFF
#pragma config MVECEN = OFF
#pragma config IVT1WAY = OFF
#pragma config LPBOREN = OFF
#pragma config BOREN = SBORDIS

// CONFIG2H
#pragma config BORV = VBOR_2P45
#pragma config ZCD = OFF
#pragma config PPS1WAY = OFF
#pragma config STVREN = ON
#pragma config DEBUG = OFF
#pragma config XINST = OFF

// CONFIG3L
#pragma config WDTCPS = WDTCPS_31
#pragma config WDTE = OFF

// CONFIG3H
#pragma config WDTCWS = WDTCWS_7
#pragma config WDTCCS = SC

// CONFIG4L
#pragma config BBSIZE = BBSIZE_512
#pragma config BBEN = OFF
#pragma config SAFEN = OFF
#pragma config WRTAPP = OFF

// CONFIG4H
#pragma config WRTB = OFF
#pragma config WRTC = OFF
#pragma config WRTD = OFF
#pragma config WRTSAF = OFF
#pragma config LVP = OFF

// CONFIG5L
#pragma config CP = OFF

#define _XTAL_FREQ 64000000

// ================= LCD =================

#define RS  PORTAbits.RA0
#define EN1 PORTAbits.RA1
#define D4  PORTAbits.RA2
#define D5  PORTAbits.RA3
#define D6  PORTAbits.RA4
#define D7  PORTAbits.RA5

#include <xc.h>
#include "lcd.h"
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

// ================= SHT30 =================

// Adresse 0x44 (broche ADDR a GND). Si ADDR a VCC : 0x8A / 0x8B
#define SHT30_ADDR_WRITE 0x88
#define SHT30_ADDR_READ  0x89

// Temperature en dixiemes : 234 -> 23.4 C ; humidite en entier : 46 -> 46 %.
typedef struct
{
    int16_t  temperature;
    uint8_t  humidite;  // Pourcentage entier de 0 a 100.

} SHT30_Data;

// Valeurs renvoyees par SHT30_GetData() en cas d'erreur de lecture
#define SHT30_ERREUR_TEMP  INT16_MIN
#define SHT30_ERREUR_HUM   UINT8_MAX

// RB1 = SCL
// RB2 = SDA

#define SCL_LOW()       do { LATBbits.LATB1 = 0; TRISBbits.TRISB1 = 0; } while(0)
#define SCL_RELEASE()   do { TRISBbits.TRISB1 = 1; } while(0)

#define SDA_LOW()       do { LATBbits.LATB2 = 0; TRISBbits.TRISB2 = 0; } while(0)
#define SDA_RELEASE()   do { TRISBbits.TRISB2 = 1; } while(0)

#define SDA_READ()      PORTBbits.RB2
#define SCL_READ()      PORTBbits.RB1

#define I2C_TIMEOUT 1000

// ================= INTERRUPTIONS =================
// L'ISR doit rester tres courte : elle leve seulement un drapeau.
// La mesure I2C (20 ms) et l'envoi UART sont faits dans main().

static volatile bool boutonAppuye = false;

void __interrupt() ISR(void)
{
    // Reception UART : lire l'octet efface U1RXIF
    if (PIR3bits.U1RXIF)
    {
        uint8_t recu = U1RXB;
        (void)recu;
    }

    // Bouton RC0 (front descendant = appui)
    if (IOCCFbits.IOCCF0)
    {
        IOCCFbits.IOCCF0 = 0;
        boutonAppuye = true;
    }

    // Autres broches IOC (RA6, RA7, RC1) : effacer les drapeaux
    IOCAF = 0;
    IOCCFbits.IOCCF1 = 0;
}

// ================= I2C LOGICIEL =================

static void I2C_Delay(void)
{
    __delay_us(5);
}

static bool I2C_ClockHigh(void)
{
    uint16_t timeout = I2C_TIMEOUT;

    SCL_RELEASE();

    while (!SCL_READ())
    {
        if (timeout-- == 0)
            return false;
    }

    I2C_Delay();
    return true;
}

static bool I2C_Start(void)
{
    SDA_RELEASE();

    if (!I2C_ClockHigh())
        return false;

    I2C_Delay();
    SDA_LOW();
    I2C_Delay();
    SCL_LOW();

    return true;
}

static bool I2C_Stop(void)
{
    SDA_LOW();
    I2C_Delay();

    if (!I2C_ClockHigh())
        return false;

    SDA_RELEASE();
    I2C_Delay();

    return true;
}

static bool I2C_WriteByte(uint8_t data)
{
    for (uint8_t i = 0; i < 8; i++)
    {
        SCL_LOW();

        if (data & 0x80)
            SDA_RELEASE();
        else
            SDA_LOW();

        I2C_Delay();

        if (!I2C_ClockHigh())
            return false;

        SCL_LOW();
        data <<= 1;
    }

    // Reception de l'ACK
    SDA_RELEASE();
    I2C_Delay();

    if (!I2C_ClockHigh())
        return false;

    bool ack = (SDA_READ() == 0);

    SCL_LOW();

    return ack;
}

static bool I2C_ReadByte(uint8_t *data, bool sendAck)
{
    uint8_t value = 0;

    SDA_RELEASE();

    for (uint8_t i = 0; i < 8; i++)
    {
        SCL_LOW();
        I2C_Delay();            // laisse le capteur placer son bit

        if (!I2C_ClockHigh())
            return false;

        value <<= 1;

        if (SDA_READ())
            value |= 1;

        SCL_LOW();
    }

    // ACK pour les octets suivants, NACK pour le dernier
    if (sendAck)
        SDA_LOW();
    else
        SDA_RELEASE();

    I2C_Delay();

    if (!I2C_ClockHigh())
        return false;

    SCL_LOW();
    SDA_RELEASE();

    *data = value;

    return true;
}

// ================= CRC SHT30 =================
// Polynome 0x31, valeur initiale 0xFF (datasheet Sensirion)

static uint8_t SHT30_CRC8(uint8_t *data, uint8_t len)
{
    uint8_t crc = 0xFF;

    for (uint8_t i = 0; i < len; i++)
    {
        crc ^= data[i];

        for (uint8_t j = 0; j < 8; j++)
        {
            if (crc & 0x80)
                crc = (crc << 1) ^ 0x31;
            else
                crc <<= 1;
        }
    }

    return crc;
}

// ================= INITIALISATION SHT30 =================

void SHT30_Init(void)
{
    ANSELBbits.ANSELB1 = 0;
    ANSELBbits.ANSELB2 = 0;

    ODCONBbits.ODCB1 = 1;
    ODCONBbits.ODCB2 = 1;

    LATBbits.LATB1 = 0;
    LATBbits.LATB2 = 0;

    SCL_RELEASE();
    SDA_RELEASE();
}

// ================= LECTURE SHT30 =================
// Lit la temperature (degres C) et l'humidite relative (%)

bool SHT30_Read(int16_t *temperature10, uint8_t *humidite)
{
    uint8_t data[6];

    if (temperature10 == NULL || humidite == NULL)
        return false;

    // 1. START + adresse en ecriture
    if (!I2C_Start())
        return false;

    if (!I2C_WriteByte(SHT30_ADDR_WRITE))
        goto erreur;

    // 2. Commande de mesure : 0x2400 (haute repetabilite, sans clock stretching)
    if (!I2C_WriteByte(0x24))
        goto erreur;

    if (!I2C_WriteByte(0x00))
        goto erreur;

    if (!I2C_Stop())
        return false;

    // 3. Attendre la fin de la mesure (15 ms max)
    __delay_ms(20);

    // 4. START + adresse en lecture
    if (!I2C_Start())
        return false;

    if (!I2C_WriteByte(SHT30_ADDR_READ))
        goto erreur;

    // 5. Lire les six octets : T_MSB, T_LSB, T_CRC, HR_MSB, HR_LSB, HR_CRC
    for (uint8_t i = 0; i < 6; i++)
    {
        if (!I2C_ReadByte(&data[i], i < 5))
            goto erreur;
    }

    if (!I2C_Stop())
        return false;

    // 6. Verification des CRC
    if (SHT30_CRC8(&data[0], 2) != data[2])
        return false;

    if (SHT30_CRC8(&data[3], 2) != data[5])
        return false;

    // 7. Conversions entier en dixiemes, sans float ni double.
    uint16_t rawTemp = ((uint16_t)data[0] << 8) | data[1];
    uint16_t rawHum  = ((uint16_t)data[3] << 8) | data[4];

    // La temperature SHT30 va de -45,0 a 130,0 degres C.
    int32_t temperatureCalculee10 =
        (int32_t)(((uint32_t)rawTemp * 1750UL + 32767UL) / 65535UL) - 450L;
    *temperature10 = (int16_t)temperatureCalculee10;

    // Arrondi direct de la valeur brute au pourcentage entier le plus proche.
    *humidite = (uint8_t)(((uint32_t)rawHum * 100UL + 32767UL) / 65535UL);
    return true;

erreur:
    I2C_Stop();
    return false;
}

// ================= MESURE ET ARRONDIS =================
// Retourne la temperature en dixiemes et l'humidite en pourcentage entier.
// En cas d'erreur : temperature = SHT30_ERREUR_TEMP, humidite = SHT30_ERREUR_HUM.

// Arrondit les dixiemes au multiple de 5 le plus proche (soit 0,5 degre C).
static int16_t ArrondirTemperatureDemiDegre(int16_t temperature10)
{
    int32_t valeur = temperature10;
    bool negatif = (valeur < 0);

    // Le calcul sur la valeur absolue traite symetriquement les temperatures negatives.
    if (negatif)
        valeur = -valeur;

    valeur = ((valeur + 2L) / 5L) * 5L;

    if (negatif)
        valeur = -valeur;

    return (int16_t)valeur;
}

SHT30_Data SHT30_GetData(void)
{
    SHT30_Data mesure;
    int16_t temperature10;
    uint8_t humidite;

    if (SHT30_Read(&temperature10, &humidite))
    {
        mesure.temperature = ArrondirTemperatureDemiDegre(temperature10);
        mesure.humidite    = humidite;
    }
    else
    {
        mesure.temperature = SHT30_ERREUR_TEMP;
        mesure.humidite    = SHT30_ERREUR_HUM;
    }

    return mesure;
}

// ================= AFFICHAGE =================
// Ecrit la temperature : "label + valeur en dixiemes + unite" (ex : 234 -> "23.4"),
// complete avec des espaces jusqu'a 16 caracteres

static void FormatDixiemes(char *out, const char *label, int16_t v10, const char *unite)
{
    uint16_t a10 = (v10 < 0) ? (uint16_t)(-v10) : (uint16_t)v10;

    sprintf(out, "%s%s%u.%u%s", label, (v10 < 0) ? "-" : "",
            a10 / 10, a10 % 10, unite);

    uint8_t n = (uint8_t)strlen(out);
    while (n < 16)
        out[n++] = ' ';
    out[16] = '\0';
}

// Affiche une mesure sur le LCD (ou le message d'erreur)
static void AfficherMesure(SHT30_Data m)
{
    char ligne[17];

    if (m.temperature != SHT30_ERREUR_TEMP)
    {
        // Ligne 1 : temperature  (0xDF = symbole degre sur LCD HD44780)
        FormatDixiemes(ligne, "T : ", m.temperature, "\xDF" "C");
        Lcd_Set_Cursor(1, 1);
        Lcd_Write_String(ligne);

        // Ligne 2 : humidite relative
        // Affiche directement le pourcentage entier, sans chiffre decimal.
        sprintf(ligne, "HR: %u %%", (unsigned int)m.humidite);
        uint8_t n = (uint8_t)strlen(ligne);
        while (n < 16)
            ligne[n++] = ' ';
        ligne[16] = '\0';
        Lcd_Set_Cursor(2, 1);
        Lcd_Write_String(ligne);
    }
    else
    {
        Lcd_Set_Cursor(1, 1);
        Lcd_Write_String("Erreur capteur  ");

        Lcd_Set_Cursor(2, 1);
        Lcd_Write_String("Verif connexion ");
    }
}

// ================= UART (console) =================
// TX sur RC6, 9600 bauds, 8N1

static void UART1_Write(uint8_t c)
{
    while (!PIR3bits.U1TXIF);   // attendre que le buffer d'emission soit libre
    U1TXB = c;
}

static void UART1_WriteString(const char *s)
{
    while (*s)
        UART1_Write((uint8_t)*s++);
}

// Envoie la mesure en JSON sur la console : {"t":235,"h":46}.
// En cas d'erreur capteur : {"err":1}
static void EnvoyerMesure(SHT30_Data m)
{
    char trame[32];

    if (m.temperature != SHT30_ERREUR_TEMP)
        sprintf(trame, "{\"t\":%d,\"h\":%u}\r\n",
                m.temperature, (unsigned int)m.humidite);
    else
        sprintf(trame, "{\"err\":1}\r\n");

    UART1_WriteString(trame);
}

// ================= PROGRAMME PRINCIPAL =================

void main(void)
{
    SHT30_Data mesure;
    uint8_t compteur = 0;

    // Configuration des ports
    TRISA = 0b11000000;
    TRISB = 0b00000110;
    TRISC = 0b10010011;

    ANSELA = 0;
    ANSELB = 0;
    ANSELC = 0;

    PORTB = 0;
    PORTC = 0;

    // RB1 et RB2 : I2C logiciel (open-drain)
    ODCONBbits.ODCB1 = 1;
    ODCONBbits.ODCB2 = 1;

    // UART
    U1RXPPS = 0b00010111;
    RC6PPS = 0b00010011;

    U1CON0 = 0b10100000;
    U1CON1 = 0b10000000;
    U1CON2 = 0;
    U1BRG = 1666;

    // SPI
    SPI1SDIPPS = 0b00010100;
    RC5PPS = 0b00011111;
    RC3PPS = 0b00011110;

    SPI1CON0 = 0b00000010;
    SPI1CON1 = 0b11000000;

    SPI1TWIDTH = 0;
    SPI1TCNTL = 0;
    SPI1TCNTH = 0;

    SPI1CLK = 0b00000010;
    SPI1BAUD = 100;

    // Interruptions
    INTCON0 = 0b10000000;

    PIE0bits.IOCIE = 1;         // active les interruptions sur changement d'etat
    IOCAN = 0b11000000;

    IOCCN = 0b00000001;         // RC0 : interruption sur front descendant (appui)
    IOCCP = 0b00000010;

    WPUCbits.WPUC0 = 1;         // pull-up interne sur RC0 (bouton vers GND)

    PIE3bits.U1RXIE = 1;

    // LCD
    Lcd_Init();
    Lcd_Clear();

    // SHT30
    SHT30_Init();

    // UART reception
    U1CON0bits.RXEN = 1;

    UART1_WriteString("SHT30 pret - appuyer sur RC0\r\n");

    // Boucle cadencee a 10 ms : le bouton est traite rapidement,
    // le LCD est rafraichi toutes les 500 ms (50 x 10 ms)
    while (1)
    {
    
        // 1. Appui sur RC0 : mesure + envoi sur la console
        if (boutonAppuye)
        {
            __delay_ms(20);                 // anti-rebond

            if (PORTCbits.RC0 == 0)         // toujours appuye -> vrai appui
            {
                mesure = SHT30_GetData();
                EnvoyerMesure(mesure);
                AfficherMesure(mesure);
            }

            while (PORTCbits.RC0 == 0);     // attendre le relachement
            __delay_ms(20);                 // anti-rebond au relachement

            boutonAppuye = false;           // ignorer les rebonds survenus entre-temps
        }

        // 2. Rafraichissement du LCD toutes les 500 ms
        if (++compteur >= 50)
        {
            compteur = 0;
            mesure = SHT30_GetData();
            AfficherMesure(mesure);
        }

        __delay_ms(10);
    }
}