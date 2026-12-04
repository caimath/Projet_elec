#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "group_sensors.h"

static void pack20(uint8_t *p, uint32_t n)
{
    p[0]=(uint8_t)(n>>12); p[1]=(uint8_t)(n>>4); p[2]=(uint8_t)(n<<4);
}

int main(void)
{
    GroupRTC_Data date;
    DateTime centralDate;
    uint8_t rtc[]={0x59,0x58,0x23,0x04,0x29,0x02,0x24};
    assert(GroupRTC_Decode(rtc,&date)==ST_OK && date.hours==23);
    assert(GroupRTC_ToCentral(&date,&centralDate)==ST_OK && centralDate.annee==2024);
    rtc[2]=0x52; assert(GroupRTC_Decode(rtc,&date)==ST_OK && date.hours==0);
    rtc[2]=0x72; assert(GroupRTC_Decode(rtc,&date)==ST_OK && date.hours==12);
    rtc[2]=0x61; assert(GroupRTC_Decode(rtc,&date)==ST_OK && date.hours==13);
    rtc[2]=0x23; rtc[6]=0x26;
    assert(GroupRTC_Decode(rtc,&date)==ST_CORRUPT);
    rtc[4]=0x28; rtc[0]=0x80;
    assert(GroupRTC_Decode(rtc,&date)==ST_CORRUPT);
    rtc[0]=0x1A; assert(GroupRTC_Decode(rtc,&date)==ST_CORRUPT);
    date=(GroupRTC_Data){59,58,23,4,28,2,26};
    assert(GroupRTC_Encode(&date,rtc)==ST_OK && rtc[6]==0x26 && rtc[0]==0x59);

    /* Vecteur CRC publie par Sensirion : CRC(BEEF)=92. */
    uint8_t sht[]={0xBE,0xEF,0x92,0xBE,0xEF,0x92};
    GroupSHT_Data humidity;
    SHT30_Data centralSht;
    assert(GroupSHT_Decode(sht,&humidity)==ST_OK);
    assert(humidity.temperature==855 && humidity.humidite==75);
    assert(GroupSHT_ToCentral(&humidity,&centralSht)==ST_OK);
    assert(centralSht.temperature==8550 && centralSht.humidite==7500);
    humidity.temperature=-55;
    assert(GroupSHT_ToCentral(&humidity,&centralSht)==ST_OK && centralSht.temperature==-550);
    humidity.temperature=INT16_MIN;
    assert(GroupSHT_ToCentral(&humidity,&centralSht)==ST_CORRUPT);
    humidity.temperature=123; sht[2]^=1;
    assert(GroupSHT_Decode(sht,&humidity)==ST_CORRUPT && humidity.temperature==123);

    /* Exemple numerique Bosch : adcT=519888, adcP=415148, environ 1006.53 hPa. */
    GroupBMP_Calibration calibration={27504,36477,26435,-1000,-10685,3024,2855,140,-7,15500,-14600,6000};
    uint8_t raw[6]; pack20(raw,415148); pack20(raw+3,519888);
    GroupBMP_Data bmp;
    BMP280_Data centralBmp;
    assert(GroupBMP_Compensate(&calibration,raw,&bmp)==ST_OK);
    assert(bmp.temperature==130 && bmp.pression==157);
    assert(GroupBMP_ToCentral(&bmp,&centralBmp)==ST_OK);
    assert(centralBmp.temperature==2500 && centralBmp.pression==10070);
    bmp=(GroupBMP_Data){0,0};
    assert(GroupBMP_ToCentral(&bmp,&centralBmp)==ST_OK && centralBmp.temperature==-4000 && centralBmp.pression==8500);
    bmp=(GroupBMP_Data){250,255};
    assert(GroupBMP_ToCentral(&bmp,&centralBmp)==ST_OK && centralBmp.temperature==8500 && centralBmp.pression==11050);
    calibration.p1=0; bmp.temperature=77;
    assert(GroupBMP_Compensate(&calibration,raw,&bmp)==ST_CORRUPT && bmp.temperature==77);
    assert(GroupRTC_Decode(NULL,&date)==ST_INVALID && GroupSHT_Decode(NULL,&humidity)==ST_INVALID);
    puts("OK: formats du groupe, BCD/12h, dates, CRC SHT30 et compensation BMP280.");
    return 0;
}
