#ifndef STATION_GROUP_SENSORS_H
#define STATION_GROUP_SENSORS_H
#include "types.h"

/* Formats natifs du fichier du groupe, sans collision avec les types centraux. */
typedef struct {
    uint8_t seconds, minutes, hours, day, date, month, year;
} GroupRTC_Data;
typedef struct { uint8_t temperature, pression; } GroupBMP_Data;
typedef struct { int16_t temperature; uint8_t humidite; } GroupSHT_Data;
typedef struct {
    uint16_t t1, p1;
    int16_t t2, t3, p2, p3, p4, p5, p6, p7, p8, p9;
} GroupBMP_Calibration;

Status GroupRTC_Decode(const uint8_t raw[7], GroupRTC_Data *out);
Status GroupRTC_Encode(const GroupRTC_Data *date, uint8_t raw[7]);
Status GroupSHT_Decode(const uint8_t raw[6], GroupSHT_Data *out);
void GroupBMP_LoadCalibration(const uint8_t raw[24], GroupBMP_Calibration *out);
Status GroupBMP_Compensate(const GroupBMP_Calibration *calibration,
                            const uint8_t raw[6], GroupBMP_Data *out);
Status GroupRTC_ToCentral(const GroupRTC_Data *source, DateTime *out);
Status GroupBMP_ToCentral(const GroupBMP_Data *source, BMP280_Data *out);
Status GroupSHT_ToCentral(const GroupSHT_Data *source, SHT30_Data *out);

Status GroupRTC_Init(void);
Status GroupRTC_Start(void);
Status GroupRTC_StartSet(const GroupRTC_Data *date);
void GroupRTC_Update(void);
Status GroupRTC_GetResult(GroupRTC_Data *out);
Status GroupRTC_GetSetResult(void);
Status GroupBMP_Init(void);
Status GroupBMP_Start(void);
void GroupBMP_Update(void);
Status GroupBMP_GetResult(GroupBMP_Data *out);
Status GroupSHT_Init(void);
Status GroupSHT_Start(void);
void GroupSHT_Update(void);
Status GroupSHT_GetResult(GroupSHT_Data *out);
#endif
