# Protocole UART v1 : contrat pour les applications

## Connexion et cadrage

- UART1 du PIC18F26K83 : **9600 bauds, 8 bits, sans parite, 1 stop (8N1)**.
- RC6 = TX de la carte, RC7 = RX de la carte. Relier TX a RX, RX a TX et GND
  a GND avec un adaptateur USB/UART de niveaux logiques compatibles avec la carte.
  L'interface est un UART logique, pas une liaison RS-232 a brancher directement.
- Commandes ASCII terminees par **LF** (`\n`), ou CRLF (`\r\n`).
- Reponses **JSON Lines** : un objet JSON complet par ligne, termine par LF.
  Aucun texte de debug n'est melange au flux UART.
- Les octets peuvent arriver en plusieurs morceaux : accumuler jusqu'au LF,
  puis decoder le JSON. Une lecture du port n'est pas necessairement une trame.
- Envoyer une seule requete a la fois. Attendre la reponse ou la fin d'export
  avant d'envoyer la suivante. Ne pas envoyer de commandes en boucle pendant DUMP.
- Les commandes contiennent au maximum 31 caracteres avant LF. Elles sont
  sensibles a la casse ; seuls les trois mots ci-dessous sont acceptes.

Le protocole produit uniquement des octets ASCII, egalement valides en UTF-8.
Il est implemente dans `serial_protocol.c`, independamment du transport injectable.
Seul UART1 est branche ici ; le Bluetooth n'est pas configure par ce changement.

## Commandes

| Requete | Action | Reponse |
|---|---|---|
| `LIVE 42\n` | Lire le dernier echantillon complet en cache | Un objet `live` |
| `STATUS 43\n` | Lire l'etat et les metadonnees | Un objet `status`, ou `error` |
| `DUMP 44\n` | Exporter le journal EEPROM courant | `begin`, zero ou plusieurs `record`, puis `end` |

Le nombre est l'**identifiant de requete**, choisi par l'application entre
0 et 65535. Toutes les reponses de cette requete reprennent cet `id`.
L'identifiant peut etre omis (`LIVE\n`) ; il vaut alors zero.
La syntaxe avec identifiant est exactement `COMMANDE`, un espace, puis des chiffres.
Les lignes vides sont ignorees. Aucune commande ne modifie les reglages,
ne lance une acquisition, ne supprime les donnees ni ne confirme leur sauvegarde.

## Champs et unites

Chaque objet contient `v: 1`, `id`, `type` et `status`.
Les valeurs de mesure sont des **entiers**, avec les memes unites en direct
et dans l'historique ; aucune virgule locale ni flottant a decoder sur la carte.

| Champ | Interpretation |
|---|---|
| `temp_centi_c` | Temperature SHT30 / 100 = degres Celsius |
| `humidity_centi_pct` | Humidite / 100 = pourcentage |
| `pressure_deci_hpa` | Pression / 10 = hPa |
| `bmp_temp_centi_c` | Temperature BMP280 / 100 = degres Celsius ; LIVE seulement |
| `timestamp_s2000` | Secondes UTC depuis le 01/01/2000, echantillon LIVE |
| `first_timestamp_s2000` | Timestamp initial du journal, transmis dans begin |
| `interval_s` | Consigne d'intervalle entre mesures, en secondes |
| `index` | Index du record, de 0 a count-1 ; pas un identifiant global |

Exemple : `2452` correspond a 24,52 C ; `6500` a 65 % ; `10130` a 1013 hPa.
Pour obtenir un timestamp Unix, ajouter **946684800** au timestamp s2000.

L'EEPROM conserve des valeurs entieres en C, %, et hPa : l'export les remet
dans les unites ci-dessus sans recreer les decimales perdues. La precision
du LIVE peut donc etre superieure a celle des records stockes.

## LIVE : cache et absence de donnees

Requete : `LIVE 42\n`

```json
{"v":1,"id":42,"type":"live","status":0,"cached":true,"timestamp_s2000":849346200,"temp_centi_c":2452,"humidity_centi_pct":6520,"pressure_deci_hpa":10132,"bmp_temp_centi_c":2345}
```

LIVE ne lance pas une nouvelle acquisition et ne consomme pas le resultat
attendu par le datalogger. Le timestamp permet de situer l'echantillon.
Un cache peut rester disponible apres une erreur ulterieure du capteur :
`status=0` signifie que la lecture de ce cache a reussi, pas qu'une mesure
vient d'etre faite ni que les capteurs fonctionnent encore a cet instant.

Si aucun echantillon valide n'existe, les champs de mesure sont absents :

```json
{"v":1,"id":42,"type":"live","status":6}
```

## STATUS

```json
{"v":1,"id":43,"type":"status","status":0,"count":12,"capacity":120,"interval_s":60,"session_state":1,"session_status":1,"storage_status":0}
```

`count` et `capacity` proviennent du backend courant, sans supposer 120 dans
l'application. `interval_s` vaut zero sur un journal vide sans cadence configuree.
`session_state` suit les valeurs de `DL_State` :

| Valeur | Etat |
|---|---|
| 0 | IDLE : session arretee |
| 1 | WAIT : attente, session active |
| 2 | ACQUIRE : acquisition/enregistrement engages |
| 3 | WRITE : reserve par l'API |
| 4 | STOPPING : fin de l'operation avant arret |
| 5 | CLEARING : purge automatique |
| 6 | FULL : memoire pleine |
| 7 | ERROR : session en erreur |

`session_status` et `storage_status` suivent la table Status ci-dessous.
Si les metadonnees sont indisponibles, STATUS repond par un objet `error`.

## DUMP : export coherent, pas de copie complete en RAM

Exemple d'un journal d'une seule mesure :

```json
{"v":1,"id":44,"type":"begin","status":0,"count":1,"first_timestamp_s2000":849346200,"interval_s":60}
{"v":1,"id":44,"type":"record","index":0,"status":0,"temp_centi_c":2400,"humidity_centi_pct":6500,"pressure_deci_hpa":10130}
{"v":1,"id":44,"type":"end","status":0,"sent":1,"count":1}
```

L'export attend la fin d'une operation EEPROM deja engagee. Il fige ensuite
le journal et relit physiquement chaque record. Pendant ce temps, les
nouveaux enregistrements et les purges attendent ; les actions concurrentes
du menu sur le journal sont refusees. Le menu reste utilisable et OFF peut
arreter la session. L'export est disponible pendant une session ON.

Apres l'envoi complet de end, le verrou est libere. La session active
reprend, ou effectue sa purge si son echeance a ete depassee. Il n'y a pas
de rattrapage des mesures manquees. Un journal vide envoie begin(count=0)
et end(sent=0,count=0), sans record.

Une erreur capteur stockee conserve sa place dans l'historique :

```json
{"v":1,"id":44,"type":"record","index":0,"status":4,"temp_centi_c":null,"humidity_centi_pct":null,"pressure_deci_hpa":null}
```

Les valeurs null ne doivent pas etre tracees comme des zeros. Elles ne
font pas echouer l'export : end peut avoir status=0 si tous les records,
y compris les records d'erreur, ont bien ete transmis.

L'EEPROM ne stocke pas de timestamp individuel. Le timestamp initial et
l'intervalle permettent seulement d'estimer les dates des records ; retards,
arrets et reprises peuvent modifier la cadence reelle. Un timestamp initial
nul peut signifier que la premiere acquisition n'a pas fourni d'heure valide.
Les index sont reutilises apres purge : ne pas les utiliser seuls comme cle
unique dans une base de donnees sur plusieurs exports/cycles.

## Erreurs et fin de transfert

| Status | Sens |
|---|---|
| 0 | ST_OK : succes |
| 1 | ST_BUSY : operation indisponible pour le moment |
| 2 | ST_INVALID : commande/parametre invalide ou journal non monte |
| 3 | ST_TIMEOUT : delai depasse |
| 4 | ST_IO : erreur de communication ou verification |
| 5 | ST_FULL : memoire pleine |
| 6 | ST_EMPTY : aucune donnee |
| 7 | ST_CORRUPT : donnees invalides |

Une commande invalide ou un DUMP refuse par une operation du menu donne :

```json
{"v":1,"id":44,"type":"error","status":1}
```

Si un DUMP accepte echoue ensuite, un objet end avec status non nul est
emis ; il peut arriver sans begin si le verrou n'a jamais pu etre acquis.
`sent` compte les lignes record completement remises a l'UART.
Un export prend au maximum **180 secondes**, attente et emission comprises.
Une erreur d'emission ou un timeout libere le journal meme si le port est
bloque ; la reponse d'erreur attend que le transport redevienne disponible.
Si une ligne a ete interrompue, un LF de resynchronisation precede end.

L'application doit ignorer les lignes incompletes/non JSON et les lignes
vides, verifier v/id, puis n'accepter un export complet que si :

1. begin a ete recu ;
2. chaque index de 0 a count-1 a ete recu exactement une fois ;
3. end contient status=0 et sent=count, avec le meme count que begin.

Une commande tronquee, trop longue, non ASCII ou recue avec une erreur UART
est rejetee jusqu'au prochain LF. En cas d'erreur RX materielle, l'id peut
etre perdu et vaut zero. Renvoyer une ligne LF pour resynchroniser si besoin,
puis retenter une requete complete. Il n'y a ni checksum applicatif ni ACK
de sauvegarde : une emission complete ne prouve pas l'archivage sur le PC.

Le cycle de purge automatique reste actif hors export. Une application
deconnectee ne pourra pas recuperer un cycle deja supprime. Sauvegarder les
exports recus dans l'application ; DUMP ne modifie pas cette politique de retention.

## Essai avant integration des applis

1. Recharger le projet MPLAB pour prendre en compte les nouvelles sources
   uart1.c et serial_protocol.c, puis recompiler et programmer la carte.
2. Ouvrir un terminal serie a 9600 8N1, sans controle de flux, fin de ligne LF.
3. Envoyer STATUS 1, LIVE 2 puis DUMP 3, une requete a la fois.
4. Verifier les unites, les identifiants, les lignes JSON et la fin d'export.
5. Refaire DUMP pendant une session ON, pres de l'echeance de purge : aucun
   journal partiellement efface ne doit etre envoye.
6. Faire ensuite un export des 120 records, puis comparer les valeurs avec
   Lire EEPROM apres OFF. Les tests PC couvrent la logique ; les niveaux
   electriques et la liaison physique restent a verifier sur la carte.
