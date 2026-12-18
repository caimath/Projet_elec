// Integration BODJONA MOTTE CARSAULT : menu du groupe + services cooperatifs.
#include "config.h"
#include <xc.h>
#include <stdio.h>
#include <string.h>
#include "acquisition.h"
#include "datalogger.h"
#include "session.h"
#include "ds1307.h"
#include "record.h"
#include "m93c66.h"
#include "platform_time.h"
#include "i2c_bus.h"
#include "uart1.h"
#include "serial_protocol.h"

#define RS LATAbits.LATA0
#define EN1 LATAbits.LATA1
#define D4 LATAbits.LATA2
#define D5 LATAbits.LATA3
#define D6 LATAbits.LATA4
#define D7 LATAbits.LATA5
#include "lcd.h"

enum { HOME, RTC_VIEW, SENSORS, DL_MENU, INTERVAL_EDIT, COUNT_EDIT, CYCLE_EDIT,
       RECORD_VIEW, CLEAR_CONFIRM, RTC_EDIT, MESSAGE };
enum { UP=1, DOWN=2, OK=4, BACK=8 };
static const char *const rootLabels[] = {"RTC", "SHT/BMP", "Datalogger"};
static const char *const loggerLabels[] = {"Session ON/OFF", "Intervalle", "Max mesures", "Cycle (min)",
                                           "Lire EEPROM", "Clear EEPROM"};
enum { LOGGER_COUNT = sizeof loggerLabels / sizeof loggerLabels[0] };
static const char *const dateLabels[] = {"Annee", "Mois", "Jour", "Heures", "Minutes", "Secondes"};
static uint8_t screen, rootCursor, loggerCursor, dateField;
static uint16_t recordIndex;
static DL_Config config = {DL_DEFAULT_INTERVAL_S,DL_CAPACITY};
static uint32_t cycleSeconds = DL_DEFAULT_CYCLE_S;
static DateTime editedDate = {2026,1,1,0,0,0};
static MeteoRecord displayedRecord;
static Status messageStatus = ST_EMPTY, refreshStatus = ST_EMPTY, readStatus = ST_EMPTY;
static bool refreshPending, startRequested, setRequested, settingClock, reading, clearing;
static uint32_t lastRefresh, lastDisplay;
static DL_State previousSessionState=DL_IDLE;
static char previousLine1[17], previousLine2[17];

static bool sessionActive(void)
{
    DL_State state = Session_GetState();
    return state == DL_WAIT || state == DL_ACQUIRE || state == DL_STOPPING || state == DL_CLEARING;
}

static void showStatus(Status status) { messageStatus = status; screen = MESSAGE; }

static const char *statusLabel(Status status)
{
    switch(status) {
    case ST_OK: return "Termine";
    case ST_BUSY: return "En cours";
    case ST_INVALID: return "Valeur invalide";
    case ST_TIMEOUT: return "Delai depasse";
    case ST_IO: return "Communication";
    case ST_FULL: return "Memoire pleine";
    case ST_EMPTY: return "Aucune donnee";
    case ST_CORRUPT: return "Donnees invalid.";
    default: return "Erreur inconnue";
    }
}

static const char *failedSensorLabel(void)
{
    switch(Acquisition_GetFailureSource()) {
    case ACQ_SOURCE_CLOCK: return "RTC";
    case ACQ_SOURCE_PRESSURE: return "BMP280";
    case ACQ_SOURCE_HUMIDITY: return "SHT30";
    default: return "Capteurs";
    }
}

static void describeAcquisition(char line1[17],char line2[17])
{
    Bus_Diagnostic fault;
    const char *cause;
    snprintf(line1,17,"%s ST:%u",failedSensorLabel(),(unsigned)refreshStatus);
    if ((refreshStatus!=ST_IO && refreshStatus!=ST_TIMEOUT) || Bus_GetLastError(&fault)!=ST_OK) {
        snprintf(line2,17,"%s",statusLabel(refreshStatus));
        return;
    }
    /* Un ancien NACK lors de la recherche d'adresse BMP ne doit pas
     * masquer un timeout ulterieur de conversion, hors transaction I2C. */
    if ((refreshStatus==ST_TIMEOUT)!=(fault.cause==BUS_FAULT_TIMEOUT)) {
        snprintf(line2,17,"%s",statusLabel(refreshStatus));
        return;
    }
    switch(fault.cause) {
    case BUS_FAULT_NACK: cause="NACK"; break;
    case BUS_FAULT_COLLISION: cause="COL"; break;
    case BUS_FAULT_RX_BUFFER: cause="BUF-RX"; break;
    case BUS_FAULT_TX_BUFFER: cause="BUF-TX"; break;
    default: cause="DELAI"; break;
    }
    snprintf(line2,17,"I2C %02X%c %s",(unsigned)fault.address,fault.reading?'R':'W',cause);
}

static void initializeBoard(void)
{
    ANSELA=0; ANSELB=0; ANSELC=0;
    LATA=0; LATB=0; LATC=0;
    TRISA=0xC0; TRISB=0x80; TRISC=0x93; /* RC4 = entree SPI EEPROM. */
    ODCONB=0x06;
    /* Timer0 appartient a Platform ; boutons scrutes avec anti-rebond en ms. */
    PIE0bits.IOCIE=0; IOCAF=0; IOCCF=0;
    Platform_InitTime(); UART1_Init(); Bus_Init(); Lcd_Init(); Lcd_Clear();
}

/* Un appui est valide au relachement. UP/DOWN se repetent apres 600 ms. */
static uint8_t pollButtons(uint32_t now)
{
    static uint8_t candidate, stable, held;
    static uint32_t changed, pressed, repeatedAt;
    static bool repeated, ready;
    uint8_t raw = (uint8_t)((PORTAbits.RA7 ? 0u : UP) | (PORTAbits.RA6 ? 0u : DOWN) |
                           (PORTCbits.RC0 ? 0u : OK) | (PORTCbits.RC1 ? 0u : BACK));
    if (!ready) { if (raw == 0u) ready=true; return 0; }
    if (raw != candidate) { candidate=raw; changed=now; }
    if (candidate != stable && (uint32_t)(now-changed) >= 20u) {
        stable=candidate;
        if (stable != 0u) { held=stable; pressed=repeatedAt=now; repeated=false; }
        else { uint8_t event=held; held=0; if (!repeated) return event; }
    }
    if ((held == UP || held == DOWN) && stable == held &&
        (uint32_t)(now-pressed) >= 600u && (uint32_t)(now-repeatedAt) >= 150u) {
        repeated=true; repeatedAt=now; return held;
    }
    return 0;
}

static uint16_t fieldValue(void)
{
    switch(dateField) {
    case 0: return editedDate.annee; case 1: return editedDate.mois;
    case 2: return editedDate.jour; case 3: return editedDate.heures;
    case 4: return editedDate.minutes; default: return editedDate.secondes;
    }
}

static void changeDate(bool up)
{
    uint16_t n=fieldValue(), minimum=dateField==0u ? 2000u : (dateField<3u ? 1u : 0u);
    uint16_t maximum=dateField==0u ? 2099u : dateField==1u ? 12u :
                     dateField==2u ? 31u : dateField==3u ? 23u : 59u;
    n=up ? (n<maximum ? n+1u : minimum) : (n>minimum ? n-1u : maximum);
    switch(dateField) {
    case 0: editedDate.annee=n; break; case 1: editedDate.mois=(uint8_t)n; break;
    case 2: editedDate.jour=(uint8_t)n; break; case 3: editedDate.heures=(uint8_t)n; break;
    case 4: editedDate.minutes=(uint8_t)n; break; default: editedDate.secondes=(uint8_t)n; break;
    }
}

static void requestRecordRead(void)
{
    if (sessionActive() || reading || startRequested || settingClock || setRequested ||
        DL_GetClearResult()==ST_BUSY || SerialProtocol_IsExporting()) { showStatus(ST_BUSY); return; }
    readStatus=DL_RequestReadIndex(recordIndex);
    if (readStatus==ST_OK) { reading=true; readStatus=ST_BUSY; }
    else showStatus(readStatus);
}

static void handleButton(uint8_t event)
{
    DL_Metadata metadata;
    if (event==0u || (event!=UP && event!=DOWN && event!=OK && event!=BACK)) return;
    if (event==BACK) {
        if (screen==HOME) return;
        screen=(screen==RTC_EDIT) ? RTC_VIEW :
               (screen==RTC_VIEW || screen==SENSORS || screen==DL_MENU) ? HOME : DL_MENU;
        return;
    }
    if (event==UP || event==DOWN) {
        bool up=event==UP;
        if (screen==HOME) rootCursor=(uint8_t)((rootCursor+(up?2u:1u))%3u);
        else if (screen==DL_MENU) loggerCursor=(uint8_t)((loggerCursor+(up?LOGGER_COUNT-1u:1u))%LOGGER_COUNT);
        else if (screen==INTERVAL_EDIT)
            config.intervalle_s=up ? (config.intervalle_s<DL_INTERVAL_MAX_S ? config.intervalle_s+1u : 1u) :
                                            (config.intervalle_s>1u ? config.intervalle_s-1u : DL_INTERVAL_MAX_S);
        else if (screen==COUNT_EDIT)
            config.nombreMesures=up ? (config.nombreMesures<DL_GetCapacity() ? config.nombreMesures+1u : 1u) :
                                             (config.nombreMesures>1u ? config.nombreMesures-1u : DL_GetCapacity());
        else if (screen==CYCLE_EDIT)
            cycleSeconds=up ? (cycleSeconds<DL_CYCLE_MAX_S ? cycleSeconds+60u : 60u) :
                              (cycleSeconds>60u ? cycleSeconds-60u : DL_CYCLE_MAX_S);
        else if (screen==RTC_EDIT) changeDate(up);
        else if (screen==RECORD_VIEW && !reading && DL_GetMetadata(&metadata)==ST_OK && metadata.count!=0u) {
            recordIndex=up ? (recordIndex+1u<metadata.count ? recordIndex+1u : 0u) :
                             (recordIndex>0u ? recordIndex-1u : metadata.count-1u);
            requestRecordRead();
        }
        return;
    }
    switch(screen) {
    case HOME: screen=rootCursor==0u ? RTC_VIEW : rootCursor==1u ? SENSORS : DL_MENU; break;
    case RTC_VIEW:
        if (sessionActive() || settingClock || setRequested || startRequested || SerialProtocol_IsExporting()) { showStatus(ST_BUSY); break; }
        (void)RTC_GetLatest(&editedDate); dateField=0; screen=RTC_EDIT; break;
    case RTC_EDIT:
        if (++dateField<6u) break;
        dateField=0; setRequested=true; showStatus(ST_BUSY); break;
    case DL_MENU:
        switch(loggerCursor) {
        case 0:
            if (sessionActive()) { Session_Stop(); showStatus(ST_OK); }
            else if (reading || settingClock || setRequested || DL_GetClearResult()==ST_BUSY || SerialProtocol_IsExporting()) showStatus(ST_BUSY);
            else { startRequested=true; showStatus(ST_BUSY); }
            break;
        case 1: screen=INTERVAL_EDIT; break;
        case 2: screen=COUNT_EDIT; break;
        case 3: screen=CYCLE_EDIT; break;
        case 4:
            recordIndex=0; screen=RECORD_VIEW; requestRecordRead(); break;
        default: screen=CLEAR_CONFIRM; break;
        }
        break;
    case INTERVAL_EDIT: case COUNT_EDIT: case CYCLE_EDIT: screen=DL_MENU; break;
    case RECORD_VIEW:
        if (!reading) requestRecordRead();
        break;
    case CLEAR_CONFIRM:
        if (settingClock || setRequested || DL_GetResetResult()==ST_BUSY || SerialProtocol_IsExporting()) { showStatus(ST_BUSY); break; }
        startRequested=false; Session_Stop();
        messageStatus=DL_RequestClear(); clearing=messageStatus==ST_OK;
        screen=MESSAGE;
        break;
    case MESSAGE: screen=DL_MENU; break;
    default: break;
    }
}

static void updateServices(uint32_t now)
{
    Mesure discarded;
    Status status;
    Acquisition_Update();
    status=Acquisition_GetStatus();
    if (status!=ST_BUSY && status!=ST_EMPTY) refreshStatus=status;
    if (refreshPending) {
        status=Acquisition_GetResult(&discarded);
        if (status!=ST_BUSY) { refreshPending=false; refreshStatus=status; }
    }
    DL_Update();
    SerialProtocol_Update(!reading && !clearing && !settingClock && !setRequested && !startRequested &&
                          DL_GetClearResult()!=ST_BUSY && DL_GetResetResult()!=ST_BUSY);
    Session_Update();
    {
        DL_State state=Session_GetState();
        if (state!=previousSessionState && (state==DL_ERROR || state==DL_FULL ||
            (state==DL_IDLE && previousSessionState!=DL_IDLE))) showStatus(Session_GetResult());
        previousSessionState=state;
    }
    if (clearing && DL_GetClearResult()!=ST_BUSY) {
        if (DL_GetClearResult()==ST_OK) Session_Init(Platform_Millis);
        clearing=false; showStatus(DL_GetClearResult());
    }
    if (reading && DL_GetStatus()!=ST_BUSY) {
        readStatus=DL_GetRecord(&displayedRecord); reading=false;
    }
    if (settingClock) {
        RTC_Update(); status=RTC_GetSetResult();
        if (status!=ST_BUSY) { settingClock=false; showStatus(status); lastRefresh=now-1000u; }
        return;
    }
    if (setRequested && !refreshPending && !sessionActive() && DL_GetStatus()!=ST_BUSY) {
        status=RTC_Set(&editedDate);
        if (status!=ST_BUSY) {
            setRequested=false; settingClock=status==ST_OK;
            if (status!=ST_OK) showStatus(status);
        }
        return;
    }
    if (startRequested && !refreshPending && !setRequested && DL_GetStatus()!=ST_BUSY) {
        status=Session_StartAuto(&config,cycleSeconds);
        if (status!=ST_BUSY) { startRequested=false; showStatus(status); }
    }
    if (!refreshPending && !sessionActive() && !setRequested && !startRequested &&
        DL_GetStatus()!=ST_BUSY && (uint32_t)(now-lastRefresh)>=1000u) {
        if (Acquisition_Request()==ST_OK) { refreshPending=true; lastRefresh=now; }
    }
    LATBbits.LATB5=sessionActive();
    LATCbits.LATC2=(uint8_t)(Session_GetCompleted()&1u);
}

static void render(char line1[17], char line2[17])
{
    DL_Metadata metadata;
    Mesure latest;
    DateTime date;
    unsigned count=DL_GetMetadata(&metadata)==ST_OK ? metadata.count : 0u;
    line1[0]=line2[0]='\0';
    switch(screen) {
    case HOME:
        snprintf(line1,17,"> %s",rootLabels[rootCursor]); snprintf(line2,17,"UP/DOWN OK"); break;
    case RTC_VIEW:
        if (RTC_GetLatest(&date)==ST_OK) {
            snprintf(line1,17,"%02u/%02u/%04u UTC",(unsigned)date.jour,(unsigned)date.mois,(unsigned)date.annee);
            snprintf(line2,17,"%02u:%02u:%02u OK:set",(unsigned)date.heures,(unsigned)date.minutes,(unsigned)date.secondes);
        } else { snprintf(line1,17,"RTC non reglee"); snprintf(line2,17,"OK: regler UTC"); }
        break;
    case RTC_EDIT:
        snprintf(line1,17,"RTC %s",dateLabels[dateField]); snprintf(line2,17,"%u OK:suivant",(unsigned)fieldValue()); break;
    case SENSORS:
        if (Acquisition_GetLatest(&latest)==ST_OK) {
            int32_t t=latest.sht.temperature;
            unsigned magnitude=(unsigned)(t<0 ? -t : t);
            snprintf(line1,17,"T:%s%u.%u H:%u%%",t<0?"-":"",magnitude/100u,(magnitude%100u)/10u,(unsigned)(latest.sht.humidite/100u));
            if (refreshStatus!=ST_OK) snprintf(line2,17,"Cache ST:%u",(unsigned)refreshStatus);
            else snprintf(line2,17,"P:%u hPa",(unsigned)(latest.bmp.pression/10u));
        } else if (refreshStatus!=ST_EMPTY && refreshStatus!=ST_BUSY && refreshStatus!=ST_OK) {
            describeAcquisition(line1,line2);
        } else { snprintf(line1,17,"Acquisition..."); snprintf(line2,17,"Patientez"); }
        break;
    case DL_MENU:
        snprintf(line1,17,"> %s",loggerLabels[loggerCursor]);
        snprintf(line2,17,"%s %u/%u",sessionActive()?"ON":"OFF",count,(unsigned)DL_GetCapacity()); break;
    case INTERVAL_EDIT:
        snprintf(line1,17,"Intervalle (s)"); snprintf(line2,17,"%lu OK:valider",(unsigned long)config.intervalle_s); break;
    case COUNT_EDIT:
        snprintf(line1,17,"Max mesures"); snprintf(line2,17,"%u OK:valider",(unsigned)config.nombreMesures); break;
    case CYCLE_EDIT:
        snprintf(line1,17,"Cycle (min)"); snprintf(line2,17,"%lu OK:valider",(unsigned long)(cycleSeconds/60u)); break;
    case RECORD_VIEW:
        if (readStatus==ST_OK && displayedRecord.erreur==ST_OK) {
            snprintf(line1,17,"#%u %dC %u%%",(unsigned)(recordIndex+1u),(int)displayedRecord.temperature,(unsigned)displayedRecord.humidite);
            snprintf(line2,17,"P:%u hPa",(unsigned)Record_PressureHpa(&displayedRecord));
        } else if (readStatus==ST_OK) {
            snprintf(line1,17,"#%u mesure ST:%u",(unsigned)(recordIndex+1u),(unsigned)displayedRecord.erreur);
            snprintf(line2,17,"Erreur capteurs");
        } else {
            snprintf(line1,17,"EEPROM ST:%u",(unsigned)readStatus);
            snprintf(line2,17,"%s",readStatus==ST_BUSY ? "Lecture..." : readStatus==ST_EMPTY ? "Aucune donnee" : "OK: relire");
        }
        break;
    case CLEAR_CONFIRM:
        snprintf(line1,17,"Effacer EEPROM ?"); snprintf(line2,17,"OK:oui RET:non"); break;
    case MESSAGE:
        if (DL_GetClearResult()==ST_BUSY || DL_GetResetResult()==ST_BUSY) {
            snprintf(line1,17,"Effacement..."); snprintf(line2,17,"Patientez");
        }
        else if (startRequested || setRequested || settingClock) { snprintf(line1,17,"Operation..."); snprintf(line2,17,"Patientez"); }
        else {
            snprintf(line1,17,"Statut ST:%u",(unsigned)messageStatus);
            if (messageStatus!=ST_OK && messageStatus!=ST_BUSY)
                snprintf(line2,17,"%s",statusLabel(messageStatus));
            else snprintf(line2,17,"%s %u/%u",sessionActive()?"ON":"OFF",count,(unsigned)DL_GetCapacity());
        }
        break;
    default: break;
    }
}

static void updateDisplay(uint32_t now)
{
    char line1[17],line2[17];
    if (Bus_IsActive() || (uint32_t)(now-lastDisplay)<100u) return;
    render(line1,line2);
    lastDisplay=now;
    if (strcmp(line1,previousLine1)==0 && strcmp(line2,previousLine2)==0) return;
    strcpy(previousLine1,line1); strcpy(previousLine2,line2);
    Lcd_Clear(); Lcd_Set_Cursor(1,1); Lcd_Write_String(line1);
    Lcd_Set_Cursor(2,1); Lcd_Write_String(line2);
}

void main(void)
{
    Status status;
    initializeBoard(); DL_Init(); Session_Init(Platform_Millis); SerialProtocol_Init(Platform_Millis);
    status=EEPROM_Init();
    if (status==ST_OK) status=Acquisition_Init();
    if (status==ST_OK) (void)DL_RequestMount();
    else showStatus(status);
    lastRefresh=Platform_Millis()-1000u;
    while(1) {
        uint32_t now=Platform_Millis();
        updateServices(now);
        handleButton(pollButtons(now));
        updateDisplay(now);
    }
}

