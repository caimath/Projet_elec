# Memoire et limites du format integre

| Element | Taille / capacite |
|---|---|
| MeteoRecord | 4 octets, verification a la compilation |
| Entetes EEPROM | 2 x 16 = 32 octets |
| Zone de records sur 512 octets | 480 octets |
| Nombre de records | 120 |
| Ancien record de 14 octets | 36 records sur 504 octets |
| Gain sur la taille d'un record | 14 -> 4 octets |

Les 120 records tiennent compte des metadonnees et du double entete.
Le chiffre precedent de 126 concernait le prototype a entete unique de
8 octets, qui ne conservait effectivement qu'une seule mesure.

Temperature SHT30 entiere signee (troncature vers zero), humidite entiere,
pression en hPa moins 850, code Status. Les decimales, la temperature BMP
et les timestamps individuels ne sont pas stockes. Le timestamp initial
et l'intervalle figurent dans les entetes. Ce ne sont pas des horodatages
individuels exacts si le traitement est retarde.

La RAM utilise des variables statiques, des tampons bornes et des tables
de fonctions persistantes. Aucune allocation dynamique. Le datalogger
reutilise une union Mesure/MeteoRecord et un tampon de record de 4 octets.
Les deux images d'entete sont traitees successivement dans un seul tampon
de 16 octets ; les metadonnees candidates seules sont conservees pour choisir
l'entete le plus recent.

Le cout RAM global comprend aussi les caches de l'acquisition, la calibration
BMP280, les tampons I2C, l'affichage, les compteurs et la pile du compilateur.
Aucun chiffre global n'est annonce sans une liaison PIC reussie et son
rapport memoire. La compilation C cible passe ; la generation finale XC8
de cet environnement echoue aussi sur un programme minimal.

