#include "config.h"
#include "m93c66.h"
#include <xc.h>
#include <stddef.h>

// Deselecter et arreter le SPI apres chaque trame.
static void terminerTrame(void)
{
    LATBbits.LATB3 = 0;
    SPI1CON2bits.TXR = 0;
    SPI1CON2bits.RXR = 0;
    SPI1CON0bits.EN = 0;
}

// Attente bornee du buffer TX, pas de la fin physique de trame.
static Status attendreTX(void)
{
    uint16_t essais = 60000u;
    while (SPI1STATUSbits.TXBE == 0)
    {
        if (--essais == 0u) return ST_TIMEOUT;
    }
    return ST_OK;
}

// Configurer le module selon le TP SPI26K83.
Status EEPROM_Init(void)
{
    SPI1SDIPPS = 0b00010100;
    RC5PPS = 0b00011111;
    RC3PPS = 0b00011110;
    SPI1CON0 = 0b00000010;
    SPI1CON1 = 0b11000000;
    SPI1CLK = 0b00000010;
    SPI1BAUD = 100;

    // WEN : autoriser les ecritures, SS actif haut.
    SPI1TWIDTH = 4;
    SPI1TCNTL = 1;
    SPI1TCNTH = 0;
    SPI1CON2bits.RXR = 0;
    SPI1CON2bits.TXR = 1;
    SPI1CON0bits.EN = 1;
    LATBbits.LATB3 = 1;
    SPI1TXB = 0b10011000;
    if (attendreTX() != ST_OK) goto erreur;
    SPI1TXB = 0b00001111;
    if (attendreTX() != ST_OK) goto erreur;
    __delay_ms(5);
    terminerTrame();
    return ST_OK;
erreur:
    terminerTrame();
    return ST_TIMEOUT;
}

// Ecriture d'un octet : trame WRITE sur 20 bits.
Status EEPROM_WriteByte(uint16_t adresse, uint8_t valeur)
{
    if (adresse >= EE_SIZE) return ST_INVALID;
    SPI1CON0bits.EN = 0;
    SPI1TWIDTH = 4;
    SPI1TCNTL = 2;
    SPI1TCNTH = 0;
    SPI1CON2bits.RXR = 0;
    SPI1CON2bits.TXR = 1;
    SPI1CON0bits.EN = 1;
    LATBbits.LATB3 = 1;

    SPI1TXB = (uint8_t)(0xA0u | ((adresse >> 4) & 0x1Fu));
    if (attendreTX() != ST_OK) goto erreur;
    SPI1TXB = (uint8_t)(((adresse & 0x0Fu) << 4) | (valeur >> 4));
    if (attendreTX() != ST_OK) goto erreur;
    SPI1TXB = (uint8_t)((valeur & 0x0Fu) << 4);
    if (attendreTX() != ST_OK) goto erreur;

    // Delais conserves du TP, a valider a l'oscilloscope.
    __delay_ms(5);
    terminerTrame();
    __delay_ms(10);
    return ST_OK;
erreur:
    terminerTrame();
    return ST_TIMEOUT;
}

// Lecture d'un octet : reprise de l'alignement du TP.
Status EEPROM_ReadByte(uint16_t adresse, uint8_t *out)
{
    uint8_t octetHaut, octetBas;
    if (adresse >= EE_SIZE || out == NULL) return ST_INVALID;
    SPI1CON0bits.EN = 0;
    SPI1TWIDTH = 0;
    SPI1TCNTL = 3;
    SPI1TCNTH = 0;
    SPI1CON2bits.TXR = 1;
    SPI1CON2bits.RXR = 1;
    SPI1CON0bits.EN = 1;
    LATBbits.LATB3 = 1;

    SPI1TXB = (uint8_t)(0xC0u | ((adresse >> 4) & 0x1Fu));
    if (attendreTX() != ST_OK) goto erreur;
    __delay_ms(5);
    (void)SPI1RXB;
    SPI1TXB = (uint8_t)((adresse & 0x0Fu) << 4);
    if (attendreTX() != ST_OK) goto erreur;
    __delay_ms(5);
    octetHaut = SPI1RXB;
    SPI1TXB = 0xFF;
    if (attendreTX() != ST_OK) goto erreur;
    __delay_ms(5);
    octetBas = SPI1RXB;
    __delay_ms(5);
    terminerTrame();
    *out = (uint8_t)((octetHaut << 4) | (octetBas >> 4));
    return ST_OK;
erreur:
    terminerTrame();
    return ST_TIMEOUT;
}
