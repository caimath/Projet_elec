// PIC18F26K83 Configuration Bit Settings
#pragma config FEXTOSC = OFF
#pragma config RSTOSC = HFINTOSC_64MHZ
#pragma config CLKOUTEN = OFF
#pragma config PR1WAY = OFF
#pragma config CSWEN = ON
#pragma config FCMEN = ON
#pragma config MCLRE = EXTMCLR
#pragma config PWRTS = PWRT_OFF
#pragma config MVECEN = OFF
#pragma config IVT1WAY = OFF
#pragma config LPBOREN = OFF
#pragma config BOREN = SBORDIS
#pragma config BORV = VBOR_2P45
#pragma config ZCD = OFF
#pragma config PPS1WAY = OFF
#pragma config STVREN = ON
#pragma config DEBUG = OFF
#pragma config XINST = OFF
#pragma config WDTCPS = WDTCPS_31
#pragma config WDTE = OFF
#pragma config WDTCWS = WDTCWS_7
#pragma config WDTCCS = SC
#pragma config BBSIZE = BBSIZE_512
#pragma config BBEN = OFF
#pragma config SAFEN = OFF
#pragma config WRTAPP = OFF
#pragma config WRTB = OFF
#pragma config WRTC = OFF
#pragma config WRTD = OFF
#pragma config WRTSAF = OFF
#pragma config LVP = OFF
#pragma config CP = OFF

#define _XTAL_FREQ 64000000

// ============================================================================
// Interrupteur du bloc de test LCD (1 = actif pour test, 0 = retire l'affichage)
// ============================================================================
#define TEST_LCD_ENABLE 1

#if TEST_LCD_ENABLE
// Association des sorties du uC aux entrees du LCD utilisees dans lcd.h
#define RS  PORTAbits.RA0
#define EN1 PORTAbits.RA1
#define D4  PORTAbits.RA2
#define D5  PORTAbits.RA3
#define D6  PORTAbits.RA4
#define D7  PORTAbits.RA5
#endif

#include <xc.h>
#include <stdint.h>
#include <stdbool.h>

#if TEST_LCD_ENABLE
#include "lcd.h"
#include <stdio.h>
#include <stdlib.h>
#endif

typedef struct
{
    int16_t temperature; // Valeur en °C * 10 (ex: 252 => 25.2 °C)
    uint16_t pression;   // Valeur en hPa * 10 (ex: 10134 => 1013.4 hPa)
} BMP280_Data;

// Adresses I2C (7 bits) : 0x76 correspond a 0xEC en ecriture (0xED en lecture)
#define BMP280_ADDR_DEFAULT 0x76
#define BMP280_ADDR_ALT     0x77

// Registres BMP280
#define BMP280_REG_ID          0xD0
#define BMP280_REG_RESET       0xE0
#define BMP280_REG_STATUS      0xF3
#define BMP280_REG_CTRL_MEAS   0xF4
#define BMP280_REG_CONFIG      0xF5
#define BMP280_REG_PRESS_MSB   0xF7
#define BMP280_REG_CALIB_START 0x88

static uint8_t  bmp_addr = BMP280_ADDR_DEFAULT;
static uint16_t dig_T1;
static int16_t  dig_T2, dig_T3;
static uint16_t dig_P1;
static int16_t  dig_P2, dig_P3, dig_P4, dig_P5, dig_P6, dig_P7, dig_P8, dig_P9;
static int32_t  t_fine;

static void I2C2_WriteReg(uint8_t addr7, uint8_t reg, uint8_t value);
static void I2C2_ReadRegs(uint8_t addr7, uint8_t reg, uint8_t *buf, uint8_t len);
static bool BMP280_Init(uint8_t *chip_id_out);
static BMP280_Data BMP280_ReadData(void);

#if TEST_LCD_ENABLE
// --- DEBUT BLOC TEST LCD (a retirer si tout est correct) ---
static void LCD_Test_Init(void) {
    Lcd_Init();
    Lcd_Clear();
    Lcd_Set_Cursor(1, 1);
    Lcd_Write_String("Test BMP280...");
}

static void LCD_Test_ShowError(uint8_t chip_id) {
    char ligne2[17];
    Lcd_Clear();
    Lcd_Set_Cursor(1, 1);
    Lcd_Write_String("Erreur BMP280");
    Lcd_Set_Cursor(2, 1);
    snprintf(ligne2, sizeof(ligne2), "ID:%d (0x%02X)", chip_id, chip_id);
    Lcd_Write_String(ligne2);
}

static void LCD_Test_ShowData(BMP280_Data d) {
    char ligne1[17];
    char ligne2[17];

    int16_t t_abs = (int16_t)abs((int)d.temperature);
    const char *signe = (d.temperature < 0) ? "-" : "";

    // d.temperature est en °C * 10 ; d.pression est en hPa * 10
    snprintf(ligne1, sizeof(ligne1), "T: %s%d.%d C      ", signe, t_abs / 10, t_abs % 10);
    snprintf(ligne2, sizeof(ligne2), "P: %u.%u hPa  ", (unsigned int)(d.pression / 10), (unsigned int)(d.pression % 10));

    Lcd_Set_Cursor(1, 1);
    Lcd_Write_String(ligne1);
    Lcd_Set_Cursor(2, 1);
    Lcd_Write_String(ligne2);
}
// --- FIN BLOC TEST LCD ---
#endif

static void Board_Init(void) {
    TRISA = 0b11000000;     // RA7 et RA6 : boutons ; RA0..RA5 : LCD
    TRISB = 0;              // RB5 et RB4 : LEDs ; RB2 : SDA2 ; RB1 : SCL2
    TRISC = 0b10000011;     // RC7 : RX1 ; RC6 : TX1 ; RC2 : LED ; RC1 et RC0 : boutons
    ANSELA = 0;
    ANSELB = 0;
    ANSELC = 0;
    ODCONB = 0b00000110;    // RB1 et RB2 en drain ouvert pour l'I2C
    PORTB = 0;
    PORTC = 0;

    // Configuration PPS
    U1RXPPS    = 0b00010111; // RC7 -> RX1
    RC6PPS     = 0b00010011; // RC6 -> TX1
    I2C2SCLPPS = 0b00001001; // RB1 -> SCL2
    I2C2SDAPPS = 0b00001010; // RB2 -> SDA2
    RB1PPS     = 0b00100011; // SCL2 -> RB1
    RB2PPS     = 0b00100100; // SDA2 -> RB2

    // Configuration I2C2 (Master 7 bits, MFINTOSC 500 kHz)
    I2C2CON0 = 0b10000100;
    I2C2CLK  = 0b00000011;

#if TEST_LCD_ENABLE
    LCD_Test_Init();
#endif
}

static void I2C2_WriteReg(uint8_t addr7, uint8_t reg, uint8_t value) {
    I2C2CON0bits.RSEN = 0;
    I2C2CNT  = 2;
    I2C2ADB1 = (uint8_t)(addr7 << 1);
    I2C2TXB  = reg;
    I2C2CON0bits.S = 1;

    while (I2C2PIRbits.SCIF == 0);
    I2C2PIRbits.SCIF = 0;
    while (I2C2STAT1bits.TXBE == 0);

    I2C2TXB = value;
    while (I2C2PIRbits.PCIF == 0);
    I2C2PIRbits.PCIF = 0;
}

static void I2C2_ReadRegs(uint8_t addr7, uint8_t reg, uint8_t *buf, uint8_t len) {
    I2C2CON0bits.RSEN = 0;
    I2C2CNT  = 1;
    I2C2ADB1 = (uint8_t)(addr7 << 1);
    I2C2TXB  = reg;
    I2C2CON0bits.S = 1;

    while (I2C2PIRbits.SCIF == 0);
    I2C2PIRbits.SCIF = 0;
    while (I2C2STAT1bits.TXBE == 0);
    while (I2C2PIRbits.PCIF == 0);
    I2C2PIRbits.PCIF = 0;

    I2C2ADB1 = (uint8_t)((addr7 << 1) | 0x01);
    I2C2CNT  = len;
    I2C2CON0bits.S = 1;

    while (I2C2PIRbits.SCIF == 0);
    I2C2PIRbits.SCIF = 0;
    I2C2CON1bits.ACKCNT = 1;

    for (uint8_t i = 0; i < len; i++) {
        while (I2C2STAT1bits.RXBF == 0);
        buf[i] = I2C2RXB;
    }

    while (I2C2PIRbits.PCIF == 0);
    I2C2PIRbits.PCIF = 0;
}

static bool BMP280_Init(uint8_t *chip_id_out) {
    uint8_t id = 0;
    const uint8_t addrs[2] = {BMP280_ADDR_DEFAULT, BMP280_ADDR_ALT};

    for (uint8_t i = 0; i < 2; i++) {
        bmp_addr = addrs[i];
        I2C2_ReadRegs(bmp_addr, BMP280_REG_ID, &id, 1);
        *chip_id_out = id;

        if (id == 0x58) {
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

static BMP280_Data BMP280_ReadData(void) {
    BMP280_Data out = {0, 0};

    // Mode force : osrs_t x1, osrs_p x1, mode = forced (01) => 0x25
    I2C2_WriteReg(bmp_addr, BMP280_REG_CTRL_MEAS, 0x25);

    uint8_t status = 0x08;
    while (status & 0x08) {
        I2C2_ReadRegs(bmp_addr, BMP280_REG_STATUS, &status, 1);
    }

    uint8_t raw[6];
    I2C2_ReadRegs(bmp_addr, BMP280_REG_PRESS_MSB, raw, 6);

    int32_t adc_P = ((int32_t)raw[0] << 12) | ((int32_t)raw[1] << 4) | (raw[2] >> 4);
    int32_t adc_T = ((int32_t)raw[3] << 12) | ((int32_t)raw[4] << 4) | (raw[5] >> 4);

    // Compensation temperature -> T_centi en 0.01 °C, puis conversion en °C * 10
    int32_t var1_t = ((((adc_T >> 3) - ((int32_t)dig_T1 << 1))) * ((int32_t)dig_T2)) >> 11;
    int32_t var2_t = (((((adc_T >> 4) - ((int32_t)dig_T1)) * ((adc_T >> 4) - ((int32_t)dig_T1))) >> 12) *
                      ((int32_t)dig_T3)) >> 14;
    t_fine = var1_t + var2_t;
    int32_t T_centi = (t_fine * 5 + 128) >> 8;

    int32_t T_dci = (T_centi >= 0) ? ((T_centi + 5) / 10) : ((T_centi - 5) / 10);
    if (T_dci < -32768) T_dci = -32768;
    if (T_dci > 32767)  T_dci = 32767;
    out.temperature = (int16_t)T_dci;

    // Compensation pression -> p en Pa * 256, puis conversion en hPa * 10 (10 Pa par unite)
    int64_t var1_p = ((int64_t)t_fine) - 128000;
    int64_t var2_p = var1_p * var1_p * (int64_t)dig_P6;
    var2_p = var2_p + ((var1_p * (int64_t)dig_P5) << 17);
    var2_p = var2_p + (((int64_t)dig_P4) << 35);
    var1_p = ((var1_p * var1_p * (int64_t)dig_P3) >> 8) + ((var1_p * (int64_t)dig_P2) << 12);
    var1_p = (((((int64_t)1) << 47) + var1_p)) * ((int64_t)dig_P1) >> 33;

    if (var1_p != 0) {
        int64_t p = 1048576 - adc_P;
        p = (((p << 31) - var2_p) * 3125) / var1_p;
        var1_p = (((int64_t)dig_P9) * (p >> 13) * (p >> 13)) >> 25;
        var2_p = (((int64_t)dig_P8) * p) >> 19;
        p = ((p + var1_p + var2_p) >> 8) + (((int64_t)dig_P7) << 4);

        int64_t p_hpa_x10 = (p + 1280) / 2560;
        if (p_hpa_x10 < 0)     p_hpa_x10 = 0;
        if (p_hpa_x10 > 65535) p_hpa_x10 = 65535;
        out.pression = (uint16_t)p_hpa_x10;
    }

    return out;
}

void main(void) {
    Board_Init();

    uint8_t chip_id = 0;
    volatile BMP280_Data mesure = {0, 0};

    __delay_ms(50);

    if (!BMP280_Init(&chip_id)) {
        PORTBbits.RB4 = 1;
#if TEST_LCD_ENABLE
        LCD_Test_ShowError(chip_id);
#endif
        while (1);
    }

    PORTCbits.RC2 = 1;

    while (1) {
        mesure = BMP280_ReadData();
        PORTBbits.RB5 = !PORTBbits.RB5;

#if TEST_LCD_ENABLE
        LCD_Test_ShowData((BMP280_Data)mesure);
#endif

        __delay_ms(500);
    }
}