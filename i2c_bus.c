#include "i2c_bus.h"
#include "platform_time.h"
#include "config.h"
#include <xc.h>
#include <stddef.h>

typedef enum { BUS_IDLE, TX_START, TX_BYTES, TX_STOP, RX_BEGIN, RX_START,
               RX_BYTES, RX_STOP, BUS_DONE } BusState;
static BusState state;
static const uint8_t *output;
static uint8_t *input;
static uint8_t address7, outputLength, inputLength, position;
static uint32_t started;
static Status result;
static Bus_Diagnostic lastError;

static void resetBus(void)
{
    I2C2CON0 = 0x04; /* Desactiver pour abandonner une transaction en echec. */
    I2C2CON1 = 0;
    I2C2CON2 = 0; /* FME=0 : MFINTOSC 500 kHz / 5 = SCL 100 kHz. */
    I2C2PIR = 0; I2C2ERR = 0;
    I2C2STAT1bits.CLRBF = 1;
    I2C2STAT1bits.RXRE = 0; I2C2STAT1bits.TXWE = 0;
    I2C2CLK = 0x03;
    I2C2CON0 = 0x84;
}

void Bus_Init(void)
{
    I2C2SCLPPS = 0x09; I2C2SDAPPS = 0x0A;
    RB1PPS = 0x23; RB2PPS = 0x24;
    ODCONB |= 0x06;
    resetBus(); state = BUS_IDLE; result = ST_EMPTY;
    lastError.cause=BUS_FAULT_NONE;
}

Status Bus_Start(uint8_t address, const uint8_t *tx, uint8_t txLength,
                 uint8_t *rx, uint8_t rxLength)
{
    if (state != BUS_IDLE) return ST_BUSY;
    if (address > 0x7Fu || (txLength == 0u && rxLength == 0u) ||
        (txLength != 0u && tx == NULL) || (rxLength != 0u && rx == NULL)) return ST_INVALID;
    address7 = address; output = tx; input = rx;
    outputLength = txLength; inputLength = rxLength; position = 0;
    started = Platform_Millis(); result = ST_BUSY;
    I2C2PIR = 0; I2C2ERR = 0; I2C2CON0bits.RSEN = 0;
    if (outputLength != 0u) {
        I2C2CNT = outputLength; I2C2ADB1 = (uint8_t)(address7 << 1);
        I2C2TXB = output[position++]; I2C2CON0bits.S = 1; state = TX_START;
    } else state = RX_BEGIN;
    return ST_OK;
}

static void finishBus(Status status)
{
    if (status != ST_OK) resetBus();
    result = status; state = BUS_DONE;
}

static void failBus(Status status, Bus_Fault cause)
{
    lastError.address=address7;
    lastError.cause=(uint8_t)cause;
    lastError.reading=(uint8_t)(state>=RX_BEGIN && state<=RX_STOP);
    finishBus(status);
}

Status Bus_GetLastError(Bus_Diagnostic *out)
{
    if (out==NULL) return ST_INVALID;
    if (lastError.cause==BUS_FAULT_NONE) return ST_EMPTY;
    *out=lastError;
    return ST_OK;
}

void Bus_Update(void)
{
    bool endOfRead;
    if (state == BUS_IDLE || state == BUS_DONE) return;
    if (I2C2ERRbits.BCLIF) { failBus(ST_IO,BUS_FAULT_COLLISION); return; }
    if (I2C2STAT1bits.RXRE) { failBus(ST_IO,BUS_FAULT_RX_BUFFER); return; }
    if (I2C2STAT1bits.TXWE) { failBus(ST_IO,BUS_FAULT_TX_BUFFER); return; }
    /* PIC18F26K83, DS40001943C figure 33-20 : le NACK envoye par le
     * maitre a la fin d'une lecture leve aussi NACKIF. Accepter ce seul cas,
     * avant ou apres copie du dernier octet, puis attendre le vrai STOP. */
    if (I2C2ERRbits.NACKIF) {
        /* Lire le compteur APRES le drapeau : le materiel peut terminer
         * la reception entre deux lectures de registres. Le calculer avant
         * NACKIF melangeait un ancien CNT avec le nouveau NACK terminal. */
        endOfRead = (state == RX_START || state == RX_BYTES || state == RX_STOP) &&
            I2C2CNT == 0u &&
            (position == inputLength ||
             (position + 1u == inputLength && I2C2STAT1bits.RXBF));
        if (!endOfRead) { failBus(ST_IO,BUS_FAULT_NACK); return; }
        I2C2ERRbits.NACKIF = 0;
    }
    if ((uint32_t)(Platform_Millis() - started) >= I2C_TIMEOUT_MS) { failBus(ST_TIMEOUT,BUS_FAULT_TIMEOUT); return; }
    switch (state) {
    case TX_START:
        if (I2C2PIRbits.SCIF) { I2C2PIRbits.SCIF = 0; state = TX_BYTES; }
        break;
    case TX_BYTES:
        if (position == outputLength) state = TX_STOP;
        else if (I2C2STAT1bits.TXBE) I2C2TXB = output[position++];
        break;
    case TX_STOP:
        if (!I2C2PIRbits.PCIF) break;
        I2C2PIRbits.PCIF = 0;
        if (inputLength != 0u) state = RX_BEGIN;
        else finishBus(ST_OK);
        break;
    case RX_BEGIN:
        I2C2PIRbits.SCIF = 0; I2C2PIRbits.PCIF = 0;
        I2C2ADB1 = (uint8_t)(((uint16_t)address7 << 1) | 1u); I2C2CNT = inputLength;
        I2C2CON1bits.ACKCNT = 1;
        position = 0; I2C2CON0bits.S = 1; state = RX_START;
        break;
    case RX_START:
        if (I2C2PIRbits.SCIF) { I2C2PIRbits.SCIF = 0; state = RX_BYTES; }
        break;
    case RX_BYTES:
        if (I2C2STAT1bits.RXBF) {
            input[position++] = I2C2RXB;
            if (position == inputLength) state = RX_STOP;
        }
        break;
    case RX_STOP:
        if (I2C2PIRbits.PCIF) { I2C2PIRbits.PCIF = 0; finishBus(ST_OK); }
        break;
    default: break;
    }
}

Status Bus_GetResult(void)
{
    Status status;
    if (state == BUS_IDLE) return ST_EMPTY;
    if (state != BUS_DONE) return ST_BUSY;
    status = result; state = BUS_IDLE;
    return status;
}

bool Bus_IsActive(void) { return state != BUS_IDLE && state != BUS_DONE; }
