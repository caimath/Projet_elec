// PIC18F26K83 Configuration Bit Settings

// CONFIG1L
#pragma config FEXTOSC = OFF           // External Oscillator Selection (Oscillator not enabled)
#pragma config RSTOSC = HFINTOSC_64MHZ // Reset Oscillator Selection (HFINTOSC with HFFRQ = 64 MHz and CDIV = 1:1)

// CONFIG1H
#pragma config CLKOUTEN = OFF // Clock out Enable bit (CLKOUT function is disabled)
#pragma config PR1WAY = OFF   // PRLOCKED One-Way Set Enable bit (PRLOCK bit can be set and cleared repeatedly)
#pragma config CSWEN = ON     // Clock Switch Enable bit (Writing to NOSC and NDIV is allowed)
#pragma config FCMEN = ON     // Fail-Safe Clock Monitor Enable bit (Fail-Safe Clock Monitor enabled)

// CONFIG2L
#pragma config MCLRE = EXTMCLR  // MCLR Enable bit
#pragma config PWRTS = PWRT_OFF // Power-up timer selection bits (PWRT is disabled)
#pragma config MVECEN = OFF     // Multi-vector enable bit (Interrupt controller does not use vector table)
#pragma config IVT1WAY = OFF    // IVTLOCK bit One-way set enable bit (IVTLOCK bit can be cleared and set repeatedly)
#pragma config LPBOREN = OFF    // Low Power BOR Enable bit (ULPBOR disabled)
#pragma config BOREN = SBORDIS  // Brown-out Reset Enable bits

// CONFIG2H
#pragma config BORV = VBOR_2P45 // Brown-out Reset Voltage Selection bits
#pragma config ZCD = OFF        // ZCD Disable bit
#pragma config PPS1WAY = OFF    // PPSLOCK bit One-Way Set Enable bit
#pragma config STVREN = ON      // Stack Full/Underflow Reset Enable bit
#pragma config DEBUG = OFF      // Debugger Enable bit
#pragma config XINST = OFF      // Extended Instruction Set Enable bit

// CONFIG3L
#pragma config WDTCPS = WDTCPS_31 // WDT Period selection bits
#pragma config WDTE = OFF         // WDT operating mode (WDT Disabled)

// CONFIG3H
#pragma config WDTCWS = WDTCWS_7 // WDT Window Select bits
#pragma config WDTCCS = SC       // WDT input clock selector

// CONFIG4L
#pragma config BBSIZE = BBSIZE_512 // Boot Block Size selection bits
#pragma config BBEN = OFF          // Boot Block enable bit
#pragma config SAFEN = OFF         // Storage Area Flash enable bit
#pragma config WRTAPP = OFF        // Application Block write protection bit

// CONFIG4H
#pragma config WRTB = OFF   // Configuration Register Write Protection bit
#pragma config WRTC = OFF   // Boot Block Write Protection bit
#pragma config WRTD = OFF   // Data EEPROM Write Protection bit
#pragma config WRTSAF = OFF // SAF Write protection bit
#pragma config LVP = OFF    // Low Voltage Programming Enable bit

// CONFIG5L
#pragma config CP = OFF // PFM and Data EEPROM Code Protection bit

#define _XTAL_FREQ 64000000 // Oscillateur interne 64 MHz

// Association des sorties du µC aux entrées du LCD utilisées dans lcd.h
#define RS LATAbits.LATA0
#define EN1 LATAbits.LATA1
#define D4 LATAbits.LATA2
#define D5 LATAbits.LATA3
#define D6 LATAbits.LATA4
#define D7 LATAbits.LATA5

#include <xc.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lcd.h"

// ============================================================================
// Structures et définitions API (RTC DS1307 & Capteur BMP280)
// ============================================================================

// Structure exposée à l'API pour la lecture complète de la RTC DS1307 (en décimal)
typedef struct
{
    uint8_t seconds; // Secondes (0 à 59)
    uint8_t minutes; // Minutes (0 à 59)
    uint8_t hours;   // Heures (0 à 23)
    uint8_t day;     // Jour de la semaine (1 à 7)
    uint8_t date;    // Jour du mois (1 à 31)
    uint8_t month;   // Mois (1 à 12)
    uint8_t year;    // Année (0 à 99, ex: 26 pour 2026)
} RTC_Data;

// Description d'un paramètre configurable de la RTC DS1307
typedef struct
{
    const char *path;  // Chemin associé (ex: "/rtc/config/year")
    const char *label; // Texte affiché en ligne 2 (ex: "Year")
    char reg;          // Adresse du registre dans le DS1307
    char min;          // Valeur décimale minimale
    char max;          // Valeur décimale maximale
    char mask;         // Masque des bits utiles du registre BCD
} RtcConfig;

// Structure exposée à l'API par le groupe BMP280 (2 octets au total)
// temperature : encodée sur uint8_t (0 = -40°C, pas de 0.5°C, max 250 = 85°C)
// pression    : encodée sur uint8_t (0 = 850 hPa, pas de 1 hPa, max 255 = 1105 hPa)
typedef struct
{
    uint8_t temperature; // (T_reelle + 40) * 2 (ex: 0 => -40°C, 130 => 25°C, 250 => 85°C)
    uint8_t pression;    // P_reelle_hPa - 850 (ex: 0 => 850 hPa, 163 => 1013 hPa, 255 => 1105 hPa)
} BMP280_Data;

#define BMP280_PRESS_OFFSET_HPA 850

// Adresses I2C (7 bits) : 0x76 correspond a 0xEC en ecriture (0xED en lecture)
#define BMP280_ADDR_DEFAULT 0x76
#define BMP280_ADDR_ALT 0x77

// Registres BMP280
#define BMP280_REG_ID 0xD0
#define BMP280_REG_RESET 0xE0
#define BMP280_REG_STATUS 0xF3
#define BMP280_REG_CTRL_MEAS 0xF4
#define BMP280_REG_CONFIG 0xF5
#define BMP280_REG_PRESS_MSB 0xF7
#define BMP280_REG_CALIB_START 0x88

// ============================================================================
// Variables globales et tables en mémoire Flash
// ============================================================================

// Table des 7 étapes de configuration (stockée en Flash via const)
const RtcConfig rtcConfigs[7] = {
    {"/rtc/config/year", "Year", 0x06, 0, 99, 0xFF},
    {"/rtc/config/month", "Month", 0x05, 1, 12, 0x1F},
    {"/rtc/config/date", "Date", 0x04, 1, 31, 0x3F},
    {"/rtc/config/day", "Day (1-7)", 0x03, 1, 7, 0x07},
    {"/rtc/config/hour", "Hour", 0x02, 0, 23, 0x3F},
    {"/rtc/config/minute", "Minute", 0x01, 0, 59, 0x7F},
    {"/rtc/config/second", "Second", 0x00, 0, 59, 0x7F}};

// Entrées du menu principal "/" (stockées en Flash via const)
const char *const menuLabels[4] = {"RTC", "BMP", "SHT", "Datalogger"};
const char *const menuPaths[4] = {"/rtc", "/bmp", "/sht", "/datalogger"};

// Drapeaux mis à 1 par les interruptions des boutons
volatile char btnUp = 0;     // RA7 : Scroll Up / +1
volatile char btnDown = 0;   // RA6 : Scroll Down / -1
volatile char btnOk = 0;     // RC0 : Ok / Valider
volatile char btnReturn = 0; // RC1 : Return / Retour

// Variables internes du capteur BMP280 (Groupe BMP280)
static uint8_t bmp_addr = BMP280_ADDR_DEFAULT;
static uint16_t dig_T1;
static int16_t dig_T2, dig_T3;
static uint16_t dig_P1;
static int16_t dig_P2, dig_P3, dig_P4, dig_P5, dig_P6, dig_P7, dig_P8, dig_P9;
static int32_t t_fine;
static bool bmp_ok = false;
static uint8_t bmp_chip_id = 0;

// ============================================================================
// Prototypes
// ============================================================================

// Fonctions RTC & Menu LCD
char getRegisterValue(char registerAddress);
void setRegisterValue(char registerAddress, char registerValue);
char bcdToDec(char bcd);
char decToBcd(char dec);
RTC_Data RTC_ReadData(void);
char readRtcField(signed char cfgIdx);
signed char findRtcConfigIndex(const char *path);
void displayScreen(const char *path, char cursor, char editValue);
char checkDataloggerTime(unsigned long deltaT, char *dataloggerOn, unsigned int *remainingSamples);

// Fonctions I2C génériques & BMP280 (Groupe BMP280)
static void I2C2_WriteReg(uint8_t addr7, uint8_t reg, uint8_t value);
static void I2C2_ReadRegs(uint8_t addr7, uint8_t reg, uint8_t *buf, uint8_t len);
bool BMP280_Init(uint8_t *chip_id_out);
BMP280_Data BMP280_ReadData(void);

// ============================================================================
// Programme principal
// ============================================================================

void main(void)
{
    char path[25] = "/";  // Chemin actuel dans le menu
    char cursor = 0;      // Position du curseur dans "/" (0 à 3)
    char editValue = 0;   // Valeur en cours d'édition dans "/rtc/config/..."
    char needRefresh = 1; // 1 = rafraîchir l'écran LCD
    char lastSeconds = 0xFF;

    // --- Paramètres de simulation du Datalogger ---
    // (À relier plus tard aux variables du sous-groupe Datalogger)
    char dataloggerOn = 1;             // 1 = datalogger actif, 0 = arrêté
    unsigned long deltaT = 5;          // Intervalle simulé : 5 secondes entre 2 mesures
    unsigned int remainingSamples = 6; // Nombre de mesures simulées avant arrêt auto

    // Configuration des entrées/sorties
    TRISA = 0b11000000; // RA7 et RA6 : boutons ; RA0..RA5 : LCD
    TRISB = 0;          // RB5 et RB4 : LEDs ; RB2 : SDA2 ; RB1 : SCL2
    TRISC = 0b10000011; // RC7 : RX1 ; RC6 : TX1 ; RC2 : LED ; RC1 et RC0 : boutons
    ANSELA = 0;
    ANSELB = 0;
    ANSELC = 0;
    ODCONB = 0b00000110; // RB1 et RB2 en drain ouvert pour l'I2C
    LATA = 0;
    LATB = 0;
    LATC = 0;

    // Configuration PPS (UART1 et I2C2)
    U1RXPPS = 0b00010111;
    RC6PPS = 0b00010011;
    I2C2SCLPPS = 0b00001001;
    I2C2SDAPPS = 0b00001010;
    RB1PPS = 0b00100011;
    RB2PPS = 0b00100100;

    // Configuration UART1 (9600 bauds)
    U1CON0 = 0b10100000;
    U1CON1 = 0b10000000;
    U1CON2 = 0;
    U1BRG = 1666;

    // Configuration I2C2 (Master, 7 bits)
    I2C2CON0 = 0b10000100;
    I2C2CLK = 0b00000011; // MFINTOSC (500 kHz)

    // Configuration de Timer0 pour l'anti-rebond / protection double-clic (~100 ms)
    // CS = 010 (Fosc/4 = 16 MHz), ASYNC = 0, CKPS = 1111 (1:32768 -> 1 tick = 2,048 ms)
    T0CON0 = 0b00000000; // Timer0 arrêté au départ, mode 8 bits (MD16 = 0), postscaler 1:1
    T0CON1 = 0b01001111; // Fosc/4 + prédiviseur 1:32768
    TMR0H = 48;          // Période = (48 + 1) * 2,048 ms = ~100 ms
    PIR3bits.TMR0IF = 0;
    PIE3bits.TMR0IE = 1; // Active l'interruption sur débordement de Timer0

    // Configuration des interruptions sur flanc descendant (RA7, RA6, RC0, RC1)
    INTCON0 = 0b10000000; // Activation globale des interruptions
    PIE0 = 0b10000000;    // Activation des interruptions "Interrupt-On-Change"
    IOCAN = 0b11000000;   // Flanc descendant sur RA7 et RA6
    IOCCN = 0b00000011;   // Flanc descendant sur RC0 et RC1

    Lcd_Init();
    Lcd_Clear();
    __delay_ms(200);

    // Démarrage de l'oscillateur du DS1307 si le bit 7 (CH) est à 1
    if ((getRegisterValue(0x00) & 0x80) != 0)
    {
        setRegisterValue(0x00, 0x00);
    }

    // Initialisation du capteur BMP280 (Groupe BMP280)
    bmp_ok = BMP280_Init(&bmp_chip_id);
    if (!bmp_ok)
    {
        LATBbits.LATB4 = 1; // LED RB4 signale un défaut d'initialisation du BMP280
    }

    while (1)
    {
        // Indice 0..6 si path est un écran "/rtc/config/...", sinon -1
        signed char cfgIdx = findRtcConfigIndex(path);

        // --- 1. Bouton UP (RA7) ---
        if (btnUp == 1)
        {
            btnUp = 0;

            if (strcmp(path, "/") == 0 && cursor > 0)
            {
                cursor--;
            }
            else if (cfgIdx >= 0)
            {
                editValue = (editValue < rtcConfigs[cfgIdx].max) ? editValue + 1 : rtcConfigs[cfgIdx].min;
            }
            needRefresh = 1;
        }

        // --- 2. Bouton DOWN (RA6) ---
        if (btnDown == 1)
        {
            btnDown = 0;

            if (strcmp(path, "/") == 0 && cursor < 3)
            {
                cursor++;
            }
            else if (cfgIdx >= 0)
            {
                editValue = (editValue > rtcConfigs[cfgIdx].min) ? editValue - 1 : rtcConfigs[cfgIdx].max;
            }
            needRefresh = 1;
        }

        // --- 3. Bouton OK (RC0) ---
        if (btnOk == 1)
        {
            btnOk = 0;

            if (strcmp(path, "/") == 0)
            {
                strcpy(path, menuPaths[cursor]);
                lastSeconds = 0xFF;
            }
            else if (strcmp(path, "/rtc") == 0)
            {
                // Démarre la configuration au premier élément ("/rtc/config/year")
                strcpy(path, rtcConfigs[0].path);
                editValue = readRtcField(0);
            }
            else if (cfgIdx >= 0)
            {
                // Enregistre la valeur courante dans le registre DS1307
                setRegisterValue(rtcConfigs[cfgIdx].reg, decToBcd(editValue) & rtcConfigs[cfgIdx].mask);

                if (cfgIdx + 1 < 7)
                {
                    // Passe automatiquement au paramètre suivant
                    strcpy(path, rtcConfigs[cfgIdx + 1].path);
                    editValue = readRtcField(cfgIdx + 1);
                }
                else
                {
                    // Dernier paramètre validé : retour à "/rtc"
                    strcpy(path, "/rtc");
                    lastSeconds = 0xFF;
                }
            }
            needRefresh = 1;
        }

        // --- 4. Bouton RETURN (RC1) ---
        if (btnReturn == 1)
        {
            btnReturn = 0;

            if (cfgIdx >= 0)
            {
                strcpy(path, "/rtc");
                lastSeconds = 0xFF;
            }
            else if (strcmp(path, "/") != 0)
            {
                strcpy(path, "/");
            }
            needRefresh = 1;
        }

        // --- 5. Vérification temporelle du Datalogger ("check time quand datalogger est ON") ---
        // LED RB5 témoigne que le datalogger est actif ; LED RC2 bascule à chaque mesure déclenchée
        LATBbits.LATB5 = dataloggerOn;
        if (checkDataloggerTime(deltaT, &dataloggerOn, &remainingSamples) == 1)
        {
            LATCbits.LATC2 = !LATCbits.LATC2; // Simulation d'une sauvegarde EEPROM
        }

        // --- 6. Rafraîchissement chaque seconde dans "/rtc" et "/bmp" ---
        if (strcmp(path, "/rtc") == 0 || strcmp(path, "/bmp") == 0)
        {
            char currentSeconds = getRegisterValue(0x00) & 0x7F;
            if (currentSeconds != lastSeconds)
            {
                lastSeconds = currentSeconds;
                needRefresh = 1;
            }
        }

        // --- 7. Mise à jour du LCD ---
        if (needRefresh == 1)
        {
            displayScreen(path, cursor, editValue);
            needRefresh = 0;
        }

        __delay_ms(10);
    }
}

// ============================================================================
// Routine d'interruption : boutons + temporisation globale anti-rebond (Timer0)
// ============================================================================

void __interrupt() fonc(void)
{
    // 1. Détection d'un appui bouton (uniquement si la protection n'est pas active)
    if (PIE0bits.IOCIE == 1 && (IOCAF != 0 || IOCCF != 0))
    {
        if (IOCAFbits.IOCAF7 == 1)
        {
            btnUp = 1;
        }
        else if (IOCAFbits.IOCAF6 == 1)
        {
            btnDown = 1;
        }
        else if (IOCCFbits.IOCCF0 == 1)
        {
            btnOk = 1;
        }
        else if (IOCCFbits.IOCCF1 == 1)
        {
            btnReturn = 1;
        }

        // Protection globale écrite une seule fois pour tous les boutons :
        IOCAF = 0;          // Acquitte tous les flags IOC du port A
        IOCCF = 0;          // Acquitte tous les flags IOC du port C
        PIE0bits.IOCIE = 0; // Bloque toute nouvelle interruption bouton pendant ~100 ms
        TMR0L = 0;          // Remet le compteur Timer0 à zéro
        PIR3bits.TMR0IF = 0;
        T0CON0bits.EN = 1; // Démarre la temporisation Timer0
    }

    // 2. Fin de la fenêtre de protection anti-rebond / double-clic (~100 ms écoulées)
    if (PIR3bits.TMR0IF == 1)
    {
        T0CON0bits.EN = 0;   // Arrête Timer0
        PIR3bits.TMR0IF = 0; // Acquitte le flag Timer0
        IOCAF = 0;           // Ignore les rebonds survenus pendant les ~100 ms
        IOCCF = 0;
        PIE0bits.IOCIE = 1; // Réautorise les interruptions boutons
    }
}

// ============================================================================
// Fonctions API RTC DS1307 & Datalogger
// ============================================================================

// Lit l'ensemble des registres horaires de la DS1307 et retourne une structure
// RTC_Data avec toutes les valeurs converties en décimal pour l'API.
RTC_Data RTC_ReadData(void)
{
    RTC_Data out;
    out.seconds = (uint8_t)bcdToDec(getRegisterValue(0x00) & 0x7F);
    out.minutes = (uint8_t)bcdToDec(getRegisterValue(0x01) & 0x7F);
    out.hours = (uint8_t)bcdToDec(getRegisterValue(0x02) & 0x3F);
    out.day = (uint8_t)bcdToDec(getRegisterValue(0x03) & 0x07);
    out.date = (uint8_t)bcdToDec(getRegisterValue(0x04) & 0x3F);
    out.month = (uint8_t)bcdToDec(getRegisterValue(0x05) & 0x1F);
    out.year = (uint8_t)bcdToDec(getRegisterValue(0x06));
    return out;
}

// Vérifie si deltaT secondes se sont écoulées lorsque le datalogger est ON.
// Retourne 1 lorsqu'une mesure doit être enregistrée, 0 sinon.
char checkDataloggerTime(unsigned long deltaT, char *dataloggerOn, unsigned int *remainingSamples)
{
    static unsigned long lastSampleSec = 0xFFFFFFFF; // 0xFFFFFFFF = aucune mesure encore faite

    if (*dataloggerOn == 0)
    {
        lastSampleSec = 0xFFFFFFFF; // Réinitialise si le datalogger est arrêté
        return 0;
    }

    // Lecture de l'heure courante via l'API RTC et conversion en secondes depuis minuit
    RTC_Data now = RTC_ReadData();
    unsigned long nowSec = ((unsigned long)now.hours * 3600UL) +
                           ((unsigned long)now.minutes * 60UL) +
                           (unsigned long)now.seconds;

    // Calcul du temps écoulé depuis la dernière mesure (avec gestion du passage à minuit)
    unsigned long elapsed = 0;
    if (lastSampleSec != 0xFFFFFFFF)
    {
        if (nowSec >= lastSampleSec)
        {
            elapsed = nowSec - lastSampleSec;
        }
        else
        {
            elapsed = (86400UL - lastSampleSec) + nowSec;
        }
    }

    // Déclenche immédiatement au démarrage (lastSampleSec == 0xFFFFFFFF) ou après deltaT secondes
    if (lastSampleSec == 0xFFFFFFFF || elapsed >= deltaT)
    {
        lastSampleSec = nowSec;

        if (*remainingSamples > 0)
        {
            (*remainingSamples)--;
            if (*remainingSamples == 0)
            {
                *dataloggerOn = 0; // Arrêt automatique quand toutes les mesures sont faites
            }
        }
        return 1;
    }

    return 0;
}

// Retourne l'indice (0..6) dans rtcConfigs[] correspondant au path, ou -1 sinon
signed char findRtcConfigIndex(const char *path)
{
    for (signed char i = 0; i < 7; i++)
    {
        if (strcmp(path, rtcConfigs[i].path) == 0)
        {
            return i;
        }
    }
    return -1;
}

// Lit un registre du DS1307 et le convertit en décimal borné entre min et max
char readRtcField(signed char cfgIdx)
{
    char val = bcdToDec(getRegisterValue(rtcConfigs[cfgIdx].reg) & rtcConfigs[cfgIdx].mask);
    if (val < rtcConfigs[cfgIdx].min || val > rtcConfigs[cfgIdx].max)
    {
        val = rtcConfigs[cfgIdx].min;
    }
    return val;
}

// ============================================================================
// Affichage LCD selon le chemin courant
// ============================================================================

void displayScreen(const char *path, char cursor, char editValue)
{
    char line1[20] = "";
    char line2[20] = "";
    signed char cfgIdx = findRtcConfigIndex(path);

    if (strcmp(path, "/") == 0)
    {
        char topIndex = (cursor / 2) * 2;
        sprintf(line1, "%s%s", (cursor == topIndex) ? "- " : "", menuLabels[topIndex]);
        sprintf(line2, "%s%s", (cursor == topIndex + 1) ? "- " : "", menuLabels[topIndex + 1]);
    }
    else if (strcmp(path, "/rtc") == 0)
    {
        char sec = getRegisterValue(0x00) & 0x7F;
        char min = getRegisterValue(0x01) & 0x7F;
        char hour = getRegisterValue(0x02) & 0x3F;
        char date = getRegisterValue(0x04) & 0x3F;
        char month = getRegisterValue(0x05) & 0x1F;
        char year = getRegisterValue(0x06);

        sprintf(line1, "- Conf  %02x/%02x/%02x", date, month, year);
        sprintf(line2, "        %02x:%02x:%02x", hour, min, sec);
    }
    else if (cfgIdx >= 0)
    {
        sprintf(line1, (cfgIdx == 0) ? "20%02d" : "%d", (int)editValue);
        strcpy(line2, rtcConfigs[cfgIdx].label);
    }
    else if (strcmp(path, "/bmp") == 0)
    {
        if (!bmp_ok)
        {
            strcpy(line1, "Erreur BMP280");
            snprintf(line2, sizeof(line2), "ID:%d (0x%02X)", bmp_chip_id, bmp_chip_id);
        }
        else
        {
            BMP280_Data d = BMP280_ReadData();
            // d.temperature en uint8 : 0 => -40.0°C, pas de 0.5°C => en 0.1°C : (val * 5) - 400
            int16_t t_dci_deg = ((int16_t)d.temperature * 5) - 400;
            const char *signe = (t_dci_deg < 0) ? "-" : "";
            uint16_t t_abs_dci = (uint16_t)abs((int)t_dci_deg);

            // d.pression en uint8 : 0 => 850 hPa, pas de 1 hPa => val + 850
            uint16_t p_hpa = (uint16_t)d.pression + BMP280_PRESS_OFFSET_HPA;

            snprintf(line1, sizeof(line1), "T: %s%u.%u C", signe, (unsigned int)(t_abs_dci / 10), (unsigned int)(t_abs_dci % 10));
            snprintf(line2, sizeof(line2), "P: %u hPa", (unsigned int)p_hpa);
        }
    }
    else
    {
        // Pour "/sht", "/datalogger" : affiche "(SHT)", "(Datalogger)"
        sprintf(line1, "(%s)", menuLabels[cursor]);
    }

    Lcd_Clear();
    Lcd_Set_Cursor(1, 1);
    Lcd_Write_String(line1);
    Lcd_Set_Cursor(2, 1);
    Lcd_Write_String(line2);
}

// ============================================================================
// Fonctions bas niveau DS1307 (BCD & I2C)
// ============================================================================

char bcdToDec(char bcd)
{
    return ((bcd >> 4) * 10) + (bcd & 0x0F);
}

char decToBcd(char dec)
{
    return ((dec / 10) << 4) | (dec % 10);
}

char getRegisterValue(char registerAddress)
{
    char registerValue = 0;

    I2C2CNT = 1;
    I2C2ADB1 = 0b11010000;
    I2C2TXB = registerAddress;
    I2C2CON0bits.S = 1;
    while (I2C2PIRbits.SCIF == 0)
        ;
    I2C2PIRbits.SCIF = 0;
    while (I2C2STAT1bits.TXBE == 0)
        ;
    while (I2C2PIRbits.PCIF == 0)
        ;
    I2C2PIRbits.PCIF = 0;

    I2C2ADB1 = 0b11010001;
    I2C2CNT = 1;
    I2C2CON0bits.S = 1;
    while (I2C2PIRbits.SCIF == 0)
        ;
    I2C2PIRbits.SCIF = 0;
    I2C2CON1bits.ACKCNT = 1;
    while (I2C2STAT1bits.RXBF == 0)
        ;
    registerValue = I2C2RXB;
    while (I2C2PIRbits.PCIF == 0)
        ;
    I2C2PIRbits.PCIF = 0;

    return registerValue;
}

void setRegisterValue(char registerAddress, char registerValue)
{
    I2C2CON0bits.RSEN = 0;
    I2C2CNT = 2;
    I2C2ADB1 = 0b11010000;
    I2C2TXB = registerAddress;
    I2C2CON0bits.S = 1;
    while (I2C2PIRbits.SCIF == 0)
        ;
    I2C2PIRbits.SCIF = 0;
    while (I2C2STAT1bits.TXBE == 0)
        ;
    I2C2TXB = registerValue;
    while (I2C2PIRbits.PCIF == 0)
        ;
    I2C2PIRbits.PCIF = 0;
}

// ============================================================================
// Fonctions du capteur BMP280 (Groupe BMP280)
// ============================================================================

static void I2C2_WriteReg(uint8_t addr7, uint8_t reg, uint8_t value)
{
    I2C2CON0bits.RSEN = 0;
    I2C2CNT = 2;
    I2C2ADB1 = (uint8_t)(addr7 << 1);
    I2C2TXB = reg;
    I2C2CON0bits.S = 1;

    while (I2C2PIRbits.SCIF == 0)
        ;
    I2C2PIRbits.SCIF = 0;
    while (I2C2STAT1bits.TXBE == 0)
        ;

    I2C2TXB = value;
    while (I2C2PIRbits.PCIF == 0)
        ;
    I2C2PIRbits.PCIF = 0;
}

static void I2C2_ReadRegs(uint8_t addr7, uint8_t reg, uint8_t *buf, uint8_t len)
{
    I2C2CON0bits.RSEN = 0;
    I2C2CNT = 1;
    I2C2ADB1 = (uint8_t)(addr7 << 1);
    I2C2TXB = reg;
    I2C2CON0bits.S = 1;

    while (I2C2PIRbits.SCIF == 0)
        ;
    I2C2PIRbits.SCIF = 0;
    while (I2C2STAT1bits.TXBE == 0)
        ;
    while (I2C2PIRbits.PCIF == 0)
        ;
    I2C2PIRbits.PCIF = 0;

    I2C2ADB1 = (uint8_t)((addr7 << 1) | 0x01);
    I2C2CNT = len;
    I2C2CON0bits.S = 1;

    while (I2C2PIRbits.SCIF == 0)
        ;
    I2C2PIRbits.SCIF = 0;
    I2C2CON1bits.ACKCNT = 1;

    for (uint8_t i = 0; i < len; i++)
    {
        while (I2C2STAT1bits.RXBF == 0)
            ;
        buf[i] = I2C2RXB;
    }

    while (I2C2PIRbits.PCIF == 0)
        ;
    I2C2PIRbits.PCIF = 0;
}

bool BMP280_Init(uint8_t *chip_id_out)
{
    uint8_t id = 0;
    const uint8_t addrs[2] = {BMP280_ADDR_DEFAULT, BMP280_ADDR_ALT};

    for (uint8_t i = 0; i < 2; i++)
    {
        bmp_addr = addrs[i];
        I2C2_ReadRegs(bmp_addr, BMP280_REG_ID, &id, 1);
        *chip_id_out = id;

        if (id == 0x58)
        {
            I2C2_WriteReg(bmp_addr, BMP280_REG_RESET, 0xB6);
            __delay_ms(10);

            uint8_t cal[24];
            I2C2_ReadRegs(bmp_addr, BMP280_REG_CALIB_START, cal, 24);

            dig_T1 = (uint16_t)((cal[1] << 8) | cal[0]);
            dig_T2 = (int16_t)((cal[3] << 8) | cal[2]);
            dig_T3 = (int16_t)((cal[5] << 8) | cal[4]);

            dig_P1 = (uint16_t)((cal[7] << 8) | cal[6]);
            dig_P2 = (int16_t)((cal[9] << 8) | cal[8]);
            dig_P3 = (int16_t)((cal[11] << 8) | cal[10]);
            dig_P4 = (int16_t)((cal[13] << 8) | cal[12]);
            dig_P5 = (int16_t)((cal[15] << 8) | cal[14]);
            dig_P6 = (int16_t)((cal[17] << 8) | cal[16]);
            dig_P7 = (int16_t)((cal[19] << 8) | cal[18]);
            dig_P8 = (int16_t)((cal[21] << 8) | cal[20]);
            dig_P9 = (int16_t)((cal[23] << 8) | cal[22]);

            // Pas de filtre IIR pour une mesure immediate a la demande
            I2C2_WriteReg(bmp_addr, BMP280_REG_CONFIG, 0x00);
            return true;
        }
    }
    return false;
}

BMP280_Data BMP280_ReadData(void)
{
    BMP280_Data out = {0, 0};

    // Mode force : osrs_t x1, osrs_p x1, mode = forced (01) => 0x25
    I2C2_WriteReg(bmp_addr, BMP280_REG_CTRL_MEAS, 0x25);

    uint8_t status = 0x08;
    while (status & 0x08)
    {
        I2C2_ReadRegs(bmp_addr, BMP280_REG_STATUS, &status, 1);
    }

    uint8_t raw[6];
    I2C2_ReadRegs(bmp_addr, BMP280_REG_PRESS_MSB, raw, 6);

    int32_t adc_P = ((int32_t)raw[0] << 12) | ((int32_t)raw[1] << 4) | (raw[2] >> 4);
    int32_t adc_T = ((int32_t)raw[3] << 12) | ((int32_t)raw[4] << 4) | (raw[5] >> 4);

    // Compensation temperature -> T_centi en 0.01 °C
    int32_t var1_t = ((((adc_T >> 3) - ((int32_t)dig_T1 << 1))) * ((int32_t)dig_T2)) >> 11;
    int32_t var2_t = (((((adc_T >> 4) - ((int32_t)dig_T1)) * ((adc_T >> 4) - ((int32_t)dig_T1))) >> 12) *
                      ((int32_t)dig_T3)) >>
                     14;
    t_fine = var1_t + var2_t;
    int32_t T_centi = (t_fine * 5 + 128) >> 8;

    // Encodage uint8 : -40°C => 0, pas de 0.5°C (50 en 0.01°C), 250 valeurs (-40°C à 85°C)
    int32_t t_shifted = T_centi + 4000;
    int32_t t_steps = (t_shifted >= 0) ? ((t_shifted + 25) / 50) : 0;
    if (t_steps < 0)
        t_steps = 0;
    if (t_steps > 250)
        t_steps = 250;
    out.temperature = (uint8_t)t_steps;

    // Compensation pression -> p en Pa * 256, puis encodage uint8 (850 hPa => 0, pas de 1 hPa)
    int64_t var1_p = ((int64_t)t_fine) - 128000;
    int64_t var2_p = var1_p * var1_p * (int64_t)dig_P6;
    var2_p = var2_p + ((var1_p * (int64_t)dig_P5) << 17);
    var2_p = var2_p + (((int64_t)dig_P4) << 35);
    var1_p = ((var1_p * var1_p * (int64_t)dig_P3) >> 8) + ((var1_p * (int64_t)dig_P2) << 12);
    var1_p = (((((int64_t)1) << 47) + var1_p)) * ((int64_t)dig_P1) >> 33;

    if (var1_p != 0)
    {
        int64_t p = 1048576 - adc_P;
        p = (((p << 31) - var2_p) * 3125) / var1_p;
        var1_p = (((int64_t)dig_P9) * (p >> 13) * (p >> 13)) >> 25;
        var2_p = (((int64_t)dig_P8) * p) >> 19;
        p = ((p + var1_p + var2_p) >> 8) + (((int64_t)dig_P7) << 4);

        int64_t p_hpa = (p + 12800) / 25600;
        int32_t p_encoded = (int32_t)p_hpa - BMP280_PRESS_OFFSET_HPA;
        if (p_encoded < 0)
            p_encoded = 0;
        if (p_encoded > 255)
            p_encoded = 255;
        out.pression = (uint8_t)p_encoded;
    }

    return out;
}