# References techniques

Le fichier du groupe est conserve dans reference/groupe_original.c.txt.
Les transactions, formats compacts et formules en sont issus et ont ete
decoupes pour une execution cooperative.

- Microchip PIC18(L)F25/26K83, DS40001943C : Timer0, registres I2C,
  buffers, horloges et PPS :
  https://www.microchip.com/content/dam/mchp/documents/MCU08/ProductDocuments/DataSheets/PIC18(L)F2526K83-Data-Sheet-DS40001943C.pdf
- Microchip, I2C Master Clock Timing : FME=0, MFINTOSC 500 kHz / 5 = 100 kHz :
  https://onlinedocs.microchip.com/oxy/GUID-04DAA7D3-9FC2-45F2-B757-157190106490-en-US-2/GUID-8EF141FA-179C-49FA-9DA3-90D4F448E55C.html
- Bosch BMP280, BST-BMP280-DS001 : calibration et compensation entiere :
  https://www.bosch-sensortec.com/media/boschsensortec/downloads/datasheets/bst-bmp280-ds001.pdf
- Sensirion SHT3x-DIS : CRC 0x31, exemple CRC(BEEF)=92, conversion des mesures :
  https://sensirion.com/media/documents/213E6A3B/63A5A569/Datasheet_SHT3x_DIS.pdf
- Analog Devices DS1307 : mode I2C standard et registres RTC :
  https://www.analog.com/media/en/technical-documentation/data-sheets/DS1307.pdf
