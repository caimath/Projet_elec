# Station météo — PIC18F26K83

**Contrat d'architecture et conventions de développement — v0.2**  
Projet d'électronique appliquée · HEH · 2026–2027  
Statut : proposition commune à valider par les coordinateurs avant intégration.

Ce README est la référence pour les sept sous-groupes. Le but est que chacun puisse développer et tester son module indépendamment, puis intégrer son code sans modifier les interfaces des autres. Il reprend les documents Architecture et Guide Datalogger v0.2, ainsi que les exercices C réalisés en cours.

## 1. Environnement commun

- Microcontrôleur : **PIC18F26K83**, oscillateur interne 64 MHz.
- MPLAB X IDE 6.20, compilateur XC8, PICkit 3 (versions exactes à figer par la coordination).
- Firmware en C ; une seule cible de compilation pour la carte finale.
- Pas de RTOS ni de serveur HTTP : les API internes sont des fonctions C ; les communications physiques utilisent I²C, SPI/Microwire et UART.
- Applications Windows et Android indépendantes du firmware, avec un protocole externe commun.

## 2. Architecture et arborescence

```text
station-meteo/
├── README.md
├── .gitignore
├── firmware/
│   ├── StationMeteo.X/          # projet MPLAB X commun
│   ├── core/
│   │   ├── main.c
│   │   ├── config.h             # constantes communes
│   │   ├── types.h              # structures et Status communs
│   │   ├── config_bits.c        # tous les #pragma config, une seule fois
│   │   ├── system.c
│   │   ├── system.h
│   │   └── interrupts.c         # ISR commune
│   ├── hal/
│   │   ├── gpio.c / gpio.h
│   │   ├── i2c2.c / i2c2.h
│   │   ├── spi1.c / spi1.h
│   │   ├── uart.c / uart.h
│   │   └── timer.c / timer.h
│   ├── drivers/
│   │   ├── lcd.c / lcd.h
│   │   ├── ds1307.c / ds1307.h
│   │   ├── bmp280.c / bmp280.h
│   │   ├── sht30.c / sht30.h
│   │   ├── m93c66.c / m93c66.h
│   │   └── hc05.c / hc05.h
│   ├── services/
│   │   ├── time_service.c / time_service.h
│   │   ├── acquisition.c / acquisition.h
│   │   ├── storage.c / storage.h
│   │   ├── protocol.c / protocol.h
│   │   └── export.c / export.h
│   └── app/
│       ├── menu.c / menu.h
│       ├── datalogger.c / datalogger.h
│       ├── bluetooth.c / bluetooth.h
│       └── pc_export.c / pc_export.h
├── applications/
│   ├── android/
│   └── windows/
├── tests/
│   ├── mocks/
│   ├── test_bmp280.c
│   ├── test_sht30.c
│   ├── test_rtc.c
│   ├── test_eeprom.c
│   ├── test_datalogger.c
│   └── test_integration.c
└── docs/
    ├── architecture/
    ├── datasheets/
    ├── oscillogrammes/
    └── rapport/
```

La notation `x.c / x.h` désigne deux fichiers distincts. Ajouter les `.c` au projet MPLAB X et configurer les chemins d'inclusion `core`, `hal`, `drivers`, `services`, `app`. Les fichiers de test possédant leur propre `main()` sont compilés dans une cible séparée, jamais dans la cible finale.

```mermaid
flowchart TD
  A[Applications : menu, logger, Bluetooth, PC] --> B[Services : acquisition, temps, stockage, export]
  B --> C[Drivers : RTC, capteurs, EEPROM, LCD, HC-05]
  C --> D[HAL : GPIO, I2C2, SPI1, UART, timer]
  D --> E[PIC18F26K83 et registres SFR]
```

Les dépendances descendent de couche en couche. `main.c` orchestre les modules. Les services n'appellent pas le menu, les drivers ne connaissent pas le Datalogger, et aucun module applicatif ne manipule les registres SFR directement. Les drivers spécialisés peuvent gérer les détails matériels délégués (p. ex. signal SS de l'EEPROM via GPIO). Pas de dépendance circulaire.

## 3. Nomenclature obligatoire après validation

| Élément | Convention | Exemple |
|---|---|---|
| Fichiers et dossiers | minuscules, `snake_case`, sans espace ni accent | `time_service.c` |
| Fonctions publiques | préfixe du module + `_` + action PascalCase | `Datalogger_GetCount()` |
| Fonctions privées | `static`, nom explicite en camelCase | `static void serialiserMesure(...)` |
| Variables et paramètres | camelCase, explicites | `nombreMesures`, `adresseEEPROM` |
| Types | PascalCase ou préfixe de module existant | `DateTime`, `BMP280_Data`, `DL_Config` |
| Constantes et macros | `UPPER_SNAKE_CASE` | `DL_CAPACITY` |
| États et erreurs | préfixe unique en majuscules | `DL_WAIT`, `ST_BUSY` |
| Gardes d'inclusion | `STATION_<MODULE>_H` | `STATION_BMP280_H` |
| Registres SFR | noms d'origine XC8, ne pas renommer | `SPI1TXB` |

Le contrat v0.2 garde les noms déjà convenus, notamment `intervalle_s`, `BMP280_Data`, `DL_Config`, `ST_OK`. Ne pas créer des variantes concurrentes telles que `BMP_Read`, `readBMP`, `SUCCESS` ou `ERROR` à la place des noms publics ci-dessous. Commentaires courts en français ; identifiants ASCII, sans accent. Une fonction = une responsabilité. Indentation de quatre espaces, accolades sur leur propre ligne. Utiliser des unités explicites dans les noms ou la documentation (ms, s, hPa, etc.).

### Exemple de fichier public : `drivers/bmp280.h`

```c
#ifndef STATION_BMP280_H
#define STATION_BMP280_H

#include "types.h"

Status BMP280_Init(void);
Status BMP280_StartMeasurement(void);
Status BMP280_GetResult(BMP280_Data *out);

#endif
```

Dans `bmp280.c`, inclure d'abord `bmp280.h`, puis les dépendances nécessaires (`config.h`, `i2c2.h`). L'état interne est `static`. Les fonctions publiques ne sont définies qu'une fois, dans le `.c` correspondant. Les `.h` ne contiennent ni définitions de fonctions ordinaires, ni variables globales modifiables. Ne jamais faire `#include "bmp280.c"`.

## 4. Fichiers de configuration et types communs

### `core/config.h`

Seul fichier de constantes partagées. La version fournie avec ce README contient `_XTAL_FREQ`, les paramètres UART, l'adresse RTC sur 7 bits, la géométrie EEPROM v0.2 et les limites du Datalogger. Les adresses effectives du BMP280 et du SHT30 ainsi que `I2C2CLK` restent à confirmer avant d'ajouter leurs constantes.

Les `#pragma config` des exercices sont déplacés dans **un seul** `config_bits.c` ; ce fichier doit être compilé une fois. Les initialisations des ports et PPS sont faites par `System_Init()` ou ses fonctions HAL déléguées. Un driver ne réécrit pas un port entier pour sa seule fonctionnalité.

### `core/types.h` — contrat partagé

Le fichier fourni contient exactement les types suivants (ne pas les redéfinir localement) :

```c
typedef enum
{
    ST_OK = 0, ST_BUSY, ST_INVALID, ST_TIMEOUT,
    ST_IO, ST_FULL, ST_EMPTY, ST_CORRUPT
} Status;

typedef struct
{
    uint16_t annee;
    uint8_t mois, jour, heures, minutes, secondes;
} DateTime;

typedef struct
{
    int16_t temperature;
    uint16_t pression;
} BMP280_Data;

typedef struct
{
    int16_t temperature;
    uint16_t humidite;
} SHT30_Data;

typedef struct
{
    uint32_t timestamp;
    BMP280_Data bmp;
    SHT30_Data sht;
} Mesure;

typedef struct
{
    uint32_t intervalle_s;
    uint16_t nombreMesures;
} DL_Config;

typedef enum
{
    DL_IDLE = 0, DL_WAIT, DL_ACQUIRE, DL_WRITE,
    DL_STOPPING, DL_CLEARING, DL_FULL, DL_ERROR
} DL_State;
```

| Donnée | Type | Unité de sortie | Exemple |
|---|---|---|---|
| Température BMP/SHT | `int16_t` | °C × 100 | `2345` = 23,45 °C ; `-550` = −5,50 °C |
| Pression | `uint16_t` | hPa × 10 | `10132` = 1013,2 hPa |
| Humidité | `uint16_t` | % HR × 100 | `6520` = 65,20 % |
| Date civile | `DateTime` | UTC, décimal, pas BCD | année `2026` |
| Timestamp | `uint32_t` | secondes depuis le 01/01/2000 00:00:00 UTC | `0` = origine |
| Temps monotone | `uint32_t` | millisecondes depuis démarrage | `1000` = 1 s |
| Intervalle de mesure | `uint32_t` | secondes | `60` = une minute |
| Index/adresse EEPROM | `uint16_t` | index logique / adresse physique | `0` / `8` |
| Octet mémoire | `uint8_t` | 0 à 255 | `0xA5` |

Les capteurs renvoient des grandeurs compensées et converties, non leurs registres bruts. Arrondir et contrôler les bornes avant conversion. Ne pas faire transiter de chaîne formatée entre les drivers et le Datalogger. Les `float` restent possibles pour les calculs internes.

## 5. Règle commune de retour des fonctions

| Retour | Signification |
|---|---|
| `ST_OK` | Opération synchrone réussie, résultat valide ; pour Start/Request/Stop/Clear, demande acceptée seulement |
| `ST_BUSY` | Ressource indisponible ou traitement en cours ; réessayer ultérieurement |
| `ST_INVALID` | Paramètre, adresse, index ou état d'appel invalide |
| `ST_TIMEOUT` | Délai maximal dépassé |
| `ST_IO` | Erreur de communication ou périphérique |
| `ST_FULL` | Mémoire pleine |
| `ST_EMPTY` | Aucune donnée/opération disponible |
| `ST_CORRUPT` | Format, CRC ou intégrité invalide |

- Une opération pouvant échouer retourne `Status`. Les données sont renvoyées via un pointeur de sortie `out`, valide uniquement si `ST_OK` (lecture/résultat). Un pointeur `NULL` est rejeté.
- Les getters simples sans échec renvoient directement leur type : `uint16_t`, `DL_State`, `uint32_t`, etc. Un prédicat renvoie `bool` ; une fonction `Update()` renvoie `void` et expose ses erreurs via l'état du module.
- Une entrée en lecture seule utilise `const`. Une requête asynchrone copie ses entrées ou spécifie leur durée de vie ; pas de pointeur conservé vers une variable locale qui disparaît.
- Toujours comparer explicitement à `ST_OK` : cette valeur vaut **0**, donc `if (StatusFunction())` est incorrect pour détecter le succès.
- Ne pas retourner `0` comme signal d'erreur d'une lecture numérique : zéro est une donnée valide.

```c
BMP280_Data data;
Status resultat = BMP280_GetResult(&data);

if (resultat == ST_OK)
{
    // Utiliser les donnees du capteur.
}
else if (resultat == ST_BUSY)
{
    // Reessayer au prochain tour de boucle.
}
else
{
    // Traiter l'erreur sans utiliser data.
}
```

## 6. Responsabilités et interfaces par groupe

Les signatures suivantes constituent les interfaces publiques proposées à figer. Les implémentations restent la responsabilité des groupes concernés.

### Groupe 1 — Coordination

**Fichiers :** `core/*`, `hal/*`, contrats partagés ; coordination du service acquisition/export.  
**Entrées :** besoins matériels et API des groupes. **Sorties :** squelette compilable, initialisation, base de temps, accès bus, gestion interruptions.

```c
Status System_Init(void);
Status I2C2_Write(uint8_t addr7, const uint8_t *src, uint8_t n);
Status I2C2_WriteRead(uint8_t addr7, const uint8_t *tx,
                     uint8_t nt, uint8_t *rx, uint8_t nr);
uint32_t Time_NowMs(void);
Status UART_TryRead(uint8_t port, uint8_t *out);
Status UART_TryWrite(uint8_t port, uint8_t byte);
```

I²C : adresse sur 7 bits ; gestion ACK/NACK, timeout et START/STOP/repeated START selon le périphérique. Le pilote HAL gère le format du registre du PIC. SPI : prendre en charge les trames Microwire non multiples de 8 bits ; la signature de transfert bas niveau est à valider avec le groupe 5. UART : `1` = PC, `2` = HC-05 ; `ST_OK` à l'écriture signifie octet accepté, pas dernier bit transmis. Buffer vide en lecture = `ST_EMPTY`, buffer TX plein = `ST_BUSY`.

### Groupe 2 — Menu LCD et RTC

**Fichiers :** `menu.c/.h`, `lcd.c/.h`, `ds1307.c/.h`, `time_service.c/.h`.  
**Entrées :** boutons, `DateTime`, données live, configuration/état Datalogger. **Sorties :** LCD, date décimale, timestamp UTC et déclenchement temporel.

```c
Status RTC_Init(void);
Status RTC_Read(DateTime *out);
Status RTC_Set(const DateTime *date);
Status RTC_GetTimestamp(uint32_t *out);
void Time_Update(void);
bool Time_IsDue(uint32_t now_ms, uint32_t since_ms,
                uint32_t interval_ms);
void Menu_Init(void);
void Menu_Update(void);
```

Conserver les fonctions LCD existantes `Lcd_Init()`, `Lcd_Clear()`, `Lcd_Set_Cursor()`, `Lcd_Write_Char()` et `Lcd_Write_String()` : déplacer leurs corps de `lcd.h` vers `lcd.c`. Le menu affiche 16 caractères par ligne, ne rafraîchit que ce qui change. Les boutons sont actifs bas ; traiter le rebond. Réutiliser `lectureRTC_registre()` et `bcd_decimal()` comme base privée du driver ; ne pas remettre la RTC à zéro à chaque démarrage. Lire une date cohérente, convertir le BCD, valider le calendrier. Le groupe définit avec la coordination le service d'échéance ; le timestamp civil ne remplace pas le temps monotone.

### Groupe 3 — BMP280

**Fichiers :** `bmp280.c/.h`. **Entrée :** demande de mesure. **Sortie :** `BMP280_Data` + `Status`.

```c
Status BMP280_Init(void);
Status BMP280_StartMeasurement(void);
Status BMP280_GetResult(BMP280_Data *out);
```

Initialiser le capteur, lire ses coefficients de calibration, appliquer la compensation pression/température, convertir selon les unités communes et attendre la fin d'une conversion sans bloquer longuement la boucle. Valider l'adresse et le mode de mesure sur la carte et la datasheet.

### Groupe 4 — SHT30

**Fichiers :** `sht30.c/.h`. **Entrée :** demande de mesure. **Sortie :** `SHT30_Data` + `Status`.

```c
Status SHT30_Init(void);
Status SHT30_StartMeasurement(void);
Status SHT30_GetResult(SHT30_Data *out);
```

Envoyer la commande de mesure, attendre la conversion, lire les données et valider le CRC du capteur. Utiliser les unités communes. Pour les deux capteurs : Start retourne `ST_OK` si accepté, GetResult retourne `ST_BUSY` avant disponibilité, puis résultat terminal (à consommer une fois) ou `ST_EMPTY` si aucune demande. L'acquisition possède les requêtes capteurs ; le menu ne lance pas des conversions concurrentes.

### Service acquisition (groupes 1 à 5)

**Fichiers :** `acquisition.c/.h`. Il assemble les deux capteurs et la RTC en une `Mesure`, conserve la dernière mesure valide pour le LCD et fournit au logger un échantillon nouveau sur demande.

```c
Status Acquisition_Request(void);
void Acquisition_Update(void);
Status Acquisition_GetResult(Mesure *out);
Status Acquisition_GetLatest(Mesure *out);
```

`GetResult` livre le résultat d'une requête ; `GetLatest` lit le cache sans le consommer (`ST_EMPTY` si aucun échantillon valide). Ne jamais remplacer une mesure en erreur par des zéros ; préserver le dernier cache valide en signalant l'échec. Pas d'accès direct aux registres dans ce service.

### Groupe 5 — Datalogger

**Fichiers :** `datalogger.c/.h`, `storage.c/.h`, `m93c66.c/.h`.  
**Entrées :** `DL_Config`, mesures, commandes. **Sorties :** état, compteur, capacité, erreur et historique `Mesure`.

```c
Status Datalogger_Init(void);
Status Datalogger_Configure(const DL_Config *config);
Status Datalogger_Start(void);
Status Datalogger_Stop(void);
void Datalogger_Update(void);
DL_State Datalogger_GetState(void);
Status Datalogger_GetLastError(void);
uint16_t Datalogger_GetCount(void);
uint16_t Datalogger_GetCapacity(void);
Status Datalogger_Read(uint16_t index, Mesure *out);
Status Datalogger_Clear(void);
```

`m93c66` gère les octets et commandes physiques, `storage` gère les enregistrements et leur intégrité, `datalogger` gère la session. Le menu et les exports utilisent exclusivement l'API Datalogger pour l'historique.

```c
/* m93c66.h */
Status EEPROM_Init(void);
Status EEPROM_StartWrite(uint16_t address, uint8_t value);
Status EEPROM_GetWriteStatus(void);
Status EEPROM_ReadByte(uint16_t address, uint8_t *out);
Status EEPROM_StartEraseAll(void);
Status EEPROM_GetEraseStatus(void);
void EEPROM_Update(void);

/* storage.h */
Status Storage_Init(void);
Status Storage_StartAppend(const Mesure *m);
Status Storage_GetAppendStatus(void);
Status Storage_Read(uint16_t index, Mesure *out);
Status Storage_StartClear(void);
Status Storage_GetClearStatus(void);
uint16_t Storage_GetCount(void);
void Storage_Update(void);
```

Les opérations Start acceptées sont suivies via leur statut ; les résultats terminaux sont consommables une fois. `Storage_Update()` appelle `EEPROM_Update()`. Intervalle 1–86400 s, cible totale 1–36 mesures. Start n'efface rien ; première mesure immédiate. Stop termine une écriture engagée avant arrêt. Clear explicite, à l'arrêt, confirmé, sans export ; afficher le succès uniquement à la fin. Lecture/export lorsque IDLE/FULL et mémoire disponible. Une erreur de journal doit être signalée, jamais effacée silencieusement.

### Groupe 6 — Bluetooth / Android

**Fichiers :** `hc05.c/.h`, `bluetooth.c/.h`, `applications/android/`.  
**Entrées :** commandes UART2, données historiques via le service d'export. **Sorties :** réponses texte/CSV, application Android connectée au HC-05.

```c
void Bluetooth_Init(void);
void Bluetooth_Update(void);
```

### Groupe 7 — PC / Windows

**Fichiers :** `pc_export.c/.h`, `applications/windows/`.  
**Entrées :** commandes UART1, données historiques via export. **Sorties :** réponses texte/CSV, interface Windows et export des données.

```c
void PC_Init(void);
void PC_Update(void);
```

**Service partagé groupes 6/7 :** `protocol.c/.h`, `export.c/.h`.

```c
Status Export_Request(uint8_t port, uint16_t first, uint16_t count);
void Export_Update(void);
```

Un seul export actif à la fois, journal verrouillé pendant l'export ; Start/Clear et deuxième export retournent `ST_BUSY`. Libérer le verrou sur fin/annulation/timeout. Parser borné par canal, même format sur les deux transports. L'export lit progressivement les mesures, sans manipuler d'adresse physique EEPROM.

## 7. Circulation des données et protocole externe

```text
BMP280_Data ──┐
SHT30_Data  ──┼── acquisition ── Mesure ── cache live ── LCD
DateTime/UTC ─┘                     │
                                    └── Datalogger ── storage ── EEPROM
                                             │
                                             └── export ── UART1 / UART2
                                                           PC / Android
```

Exemple de donnée simulée utilisable avant la fin des drivers :

```c
const Mesure mesureTest = {
    .timestamp = 12345678UL,
    .bmp = { .temperature = 2345, .pression = 10132 },
    .sht = { .temperature = 2452, .humidite = 6520 }
};
```

Le timestamp de test est fictif. Le test doit relire les données depuis la mémoire, et non afficher directement cette structure.

### Protocole commun PC / Bluetooth

ASCII, ligne terminée par `\n` (accepter `\r\n`), virgule comme séparateur, point décimal, aucun séparateur de milliers. Les commandes suivantes sont communes aux deux applications :

| Commande | Réponse |
|---|---|
| `PING` | `OK` |
| `STATUS` | `STATE,etat,count,capacity` |
| `COUNT` | `COUNT,n` |
| `GET:0` | `DATA,index,timestamp,tBmp,p,tSht,hr` puis `END` |
| `GET:ALL` | `BEGIN,n` puis n lignes `DATA,...` puis `END` |
| Erreur | `ERR,BUSY`, `ERR,INVALID`, `ERR,IO`, etc. |

Exemple de transaction (deux lignes de données fictives) :

```text
GET:ALL
BEGIN,2
DATA,0,12345678,23.45,1013.2,24.52,65.20
DATA,1,12345738,23.48,1013.1,24.55,65.10
END
```

Le timestamp externe conserve l'origine 2000 UTC. Les applications le convertissent en heure locale. Une réponse `ERR,...` termine une transaction en erreur ; ne pas présenter un export incomplet comme réussi. La représentation textuelle des états (par exemple `IDLE`, `WAIT`, `FULL`) et la longueur maximale des lignes doivent être figées dans `protocol.h` avant intégration des deux clients. Ne pas transmettre la représentation binaire brute d'un `enum` C sur l'UART.

## 8. Format mémoire commun — EEPROM v0.2

EEPROM M93C66 en organisation x8 : 512 octets, adresses `0x000` à `0x1FF`. Sélection SS active à 1 sur votre montage.

| Zone | Offset relatif | Taille | Contenu |
|---|---:|---:|---|
| En-tête | 0–7 (adresse absolue) | 8 | Signature `44 4C`, version `02`, réserve (3 octets à zéro), CRC8, marqueur `A5` |
| Record | 0–3 | 4 | Timestamp |
| Record | 4–5 | 2 | Température BMP280 signée |
| Record | 6–7 | 2 | Pression |
| Record | 8–9 | 2 | Température SHT30 signée |
| Record | 10–11 | 2 | Humidité |
| Record | 12 | 1 | CRC8 des 12 octets de données |
| Record | 13 | 1 | Marqueur de commit `0xA5`, écrit en dernier |

- Ordre des octets : big endian ; températures signées en complément à deux sur 16 bits.
- CRC8 : polynôme `0x07`, initialisation `0x00`, pas de réflexion, XOR final `0x00`. Le CRC de l'en-tête porte sur ses six premiers octets.
- Capacité : `(512 - 8) / 14 = 36` mesures complètes ; adresse du record `i` = `8 + 14*i`, indices `0..35`.
- Ne jamais écrire directement une `struct` en utilisant `sizeof(Mesure)` : sérialiser champ par champ.
- Compteur reconstruit au démarrage en scannant les enregistrements ; valider CRC et commit avant d'incrémenter le compteur. Une écriture interrompue est signalée ; aucune reprise destructive automatique.
- Configuration de session conservée en RAM ; le logger est arrêté après redémarrage.

**Attention :** le prototype de test précédent écrit 12 octets à partir de l'adresse zéro, sans en-tête ni CRC. Il n'est pas compatible avec le journal v0.2. Ne pas le lancer sur un journal à conserver ; effectuer une remise à zéro explicite de la mémoire de test avant migration. Le CRC8 détecte de nombreuses corruptions, pas toutes.

## 9. Initialisation et gestion des ressources

Configuration observée dans les six fichiers d'exercices :

| Ressource | Broches / configuration | Propriétaire |
|---|---|---|
| LCD | RA0 RS, RA1 EN1, RA2–RA5 D4–D7 | driver LCD (G2) |
| Boutons | RA6, RA7, RC0, RC1 ; actifs bas | GPIO / menu |
| LED | RC2, RB4, RB5 | GPIO |
| I²C2 | RB1 SCL, RB2 SDA ; drain ouvert | HAL I²C2 |
| SPI1 | RC3 SCK, RC4 SDI, RC5 SDO | HAL SPI1 |
| EEPROM SS | RB3, actif haut, repos bas | HAL GPIO / driver EEPROM |
| UART1 PC | RC6 TX, RC7 RX | HAL UART |
| UART2 HC-05 | RB6 TX, RB7 RX | HAL UART |
| Oscillateur | HFINTOSC 64 MHz | coordination |

PPS observés : `U1RXPPS=0x17`, `RC6PPS=0x13`, `U2RXPPS=0x0F`, `RB6PPS=0x16`, `I2C2SCLPPS=0x09`, `I2C2SDAPPS=0x0A`, `RB1PPS=0x23`, `RB2PPS=0x24`, `SPI1SDIPPS=0x14`, `RC5PPS=0x1F`, `RC3PPS=0x1E`.

Points à valider avant de figer `system.c` :

- `TRISA=0xC0`, `TRISC=0x93` (conserve RC4 en entrée SPI), `ANSELx=0`, `ODCONB=0x06` sont les bases des exemples. `TRISB` doit intégrer RB7 en entrée et la direction RB1/RB2 exigée par le module I²C2 ; confirmer selon datasheet et montage. Ne pas recopier `TRISB=0` des exercices SPI/UART.
- `I2C2CLK` vaut `0x03` dans l'exercice RTC, mais `0x00` dans SPI/INT. Retenir une configuration unique compatible avec tous les périphériques, après vérification de la fréquence SCL réelle. Confirmer l'adresse et le raccordement des capteurs BMP280/SHT30.
- SPI : reprendre `SPI1CLK=0x02`, `SPI1BAUD=100` comme point de départ à mesurer. `TXBE` ne signifie pas que le dernier bit est sorti ; vérifier le transfert complet avant SS bas. Valider la gestion RX et le cycle interne d'écriture. Les délais et attentes de l'exercice ne sont pas une preuve de fonctionnement final.
- UART : les exercices utilisent 9600 baud, BRGS=1 et BRG=1666. Vérifier la vitesse du HC-05 et le fonctionnement RX/TX. `U1TXIF`/`U2TXIF` signalent la disponibilité TX, pas nécessairement la fin sur le fil. Vérifier le drapeau de fin réelle lorsque nécessaire ; ne pas forcer un flag RXBE de lecture sans vérifier sa sémantique.
- Initialiser les sorties avec `LATx`, puis activer les modules et les interruptions après initialisation des buffers. Ne pas réinitialiser la RTC ou effacer l'EEPROM sans demande explicite.

Le fichier `config_bits.c` fourni reprend les pragmas communs de `INT26K83.c`. Les réglages de PPS, TRIS et horloge I²C ne sont volontairement pas figés dans un `system.c` prématuré.

## 10. Boucle principale et asynchronisme

Un seul `main.c` et une seule ISR (mode `MVECEN=OFF` issu des exercices). Exemple d'orchestration **à intégrer**, pas un programme complet :

```c
#include "system.h"
#include "time_service.h"
#include "acquisition.h"
#include "storage.h"
#include "datalogger.h"
#include "menu.h"
#include "bluetooth.h"
#include "pc_export.h"
#include "export.h"

void main(void)
{
    // Initialisation commune et controle des erreurs.
    if (System_Init() != ST_OK)
    {
        // Mode sur : signaler le defaut, pas d'acquisition.
        for (;;) { }
    }

    while (1)
    {
        Time_Update();
        Acquisition_Update();
        Storage_Update();
        Datalogger_Update();
        Menu_Update();
        Bluetooth_Update();
        PC_Update();
        Export_Update();
    }
}
```

`System_Init()` initialise les ressources puis les modules nécessaires dans leur ordre de dépendance ; le comportement d'un mode diagnostic reste à implémenter par les coordinateurs. Ne pas initialiser deux fois les mêmes modules.

Chaque `Update()` traite une étape et rend la main. Pas de `__delay_ms(1000)` dans une boucle de mesure, de `while` d'attente infinie sur un périphérique, ni d'export complet en une seule ISR. Les transactions courtes peuvent rester synchrones si bornées et mesurées ; les longues opérations utilisent une machine à états. Pour une échéance, comparer `(uint32_t)(now - since) >= interval_ms`, avec intervalle borné et appels réguliers. La lecture d'un compteur 32 bits partagé avec l'ISR doit être atomique sur ce PIC 8 bits.

L'ISR collecte les événements et les octets UART, gère les flags et les buffers ; pas de LCD, `sprintf`, lecture I²C ou écriture EEPROM dedans. Les variables réellement partagées avec l'ISR sont `volatile` ; cela ne suffit pas à garantir l'atomicité. Dimensionner les buffers selon la RAM et documenter le comportement en cas de débordement. Le temps maximal d'un tour de boucle doit être mesuré et accepté par l'équipe.

## 11. Intégration des exercices existants

| Fichier du cours | Migration |
|---|---|
| `UART26K83.c` | `hal/uart.c`, parser PC ; retirer le `main()` de démonstration |
| `BLU26K83.c` | `hal/uart.c`, `drivers/hc05.c`, `app/bluetooth.c` |
| `I2C26K83(1).c` | `hal/i2c2.c`, `drivers/ds1307.c` ; BCD et lecture RTC |
| `SPI26K83.c` | `hal/spi1.c`, `drivers/m93c66.c` ; adapter `write_via_spi`/`read_via_spi` au retour `Status` |
| `INT26K83.c` | `core/interrupts.c` et HAL GPIO/UART ; conserver le principe, retirer les actions de démo |
| `lcd.h` | `drivers/lcd.h` (prototypes) + `drivers/lcd.c` (corps et macros de broches) |

Ne pas copier les six `main()` et leurs configurations dans le projet commun. Les drivers BMP280/SHT30 complets ne sont pas présents dans les fichiers fournis : ils sont à développer et tester par les groupes concernés.

## 12. Git et validation avant fusion

Un dépôt commun : `main` contient une version stable, `develop` sert à l'intégration. Chaque groupe travaille sur une branche dédiée :

```text
feature/core-hal
feature/menu-rtc
feature/bmp280
feature/sht30
feature/datalogger
feature/bluetooth-android
feature/pc-windows
```

Commits courts et explicites, par exemple `feat(bmp280): ajouter lecture compensee` ou `fix(storage): verifier les bornes EEPROM`. Pas de commit des binaires de compilation, dossiers `build`, `dist`, ni paramètres IDE privés. Conserver les fichiers nécessaires au projet MPLAB X commun, notamment sa configuration partageable. Toute modification d'une signature, d'une unité, de `types.h`, `config.h`, du protocole ou du format EEPROM passe par la coordination et une mise à jour de ce README.

### Critères avant pull request

- [ ] Le module compile avec les en-têtes communs et ne duplique pas de `main`, ISR ou pragmas.
- [ ] Les prototypes, unités, types et codes de retour sont respectés.
- [ ] Les accès SFR restent dans les modules autorisés et ne modifient pas les autres périphériques.
- [ ] Les erreurs et limites sont testées : paramètres invalides, timeout, données indisponibles.
- [ ] Les attentes sont bornées ; le programme reste réactif.
- [ ] Un test autonome ou un mock permet de tester le module sans attendre les autres groupes.
- [ ] Le groupe documente ses fonctions, son organigramme et les oscillogrammes mesurés en laboratoire.

Le rapport commun demandé par le professeur contient au minimum 50 pages utiles, avec une partie théorique et pratique par groupe, les prototypes, organigrammes, trames mesurées et les solutions aux problèmes rencontrés. Le coordinateur documente la mise en commun du code.

## 13. Décisions restant à valider ensemble

Les trois fichiers communs fournis sont une base de contrat, pas un firmware prêt à flasher. Avant de coder, valider : brochage exact des capteurs, fréquence I²C, API SPI bas niveau, choix du timer et réactivité, tailles des buffers et représentation des états sur le protocole série. Désigner les responsables d'acquisition et d'export. Le format mémoire v0.2 et les interfaces doivent être acceptés par tous avant fusion.

**Sources de référence :** `Slides.pdf`, slides 97–99 (fonctions et répartition), exercices `INT26K83.c`, `lcd.h`, `BLU26K83.c`, `SPI26K83.c`, `I2C26K83(1).c`, `UART26K83.c`, et les documents `Architecture_Station_Meteo_v02` / `Guide_Datalogger_v02`. Les choix d'architecture ci-dessus sont des propositions du groupe, pas des exigences supplémentaires attribuées au professeur.
