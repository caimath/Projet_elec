# Station meteo : integration du groupe, API centrale et datalogger

Le menu RTC / SHT-BMP / Datalogger utilise maintenant les vrais pilotes adaptes
du fichier recu. La simulation qui basculait une LED est remplacee par des
enregistrements EEPROM successifs. Le fichier recu est conserve dans
`reference/groupe_original.c.txt` ; ne pas l'ajouter aux sources du PIC.

## Utilisation sur la carte

| Bouton | Action |
|---|---|
| RA7 | Monter / augmenter (repetition si maintenu) |
| RA6 | Descendre / diminuer |
| RC0 | Valider |
| RC1 | Retour / annuler |

1. Dans **RTC**, RC0 ouvre le reglage de la date et de l'heure **UTC**.
   Valider successivement annee, mois, jour, heures, minutes et secondes.
   Une date impossible est refusee. Le jour de semaine est calcule.
2. Dans **SHT/BMP**, consulter le dernier echantillon complet.
   La mention `Cache ST:n` indique que le rafraichissement a echoue : les
   valeurs affichees proviennent alors de la derniere acquisition reussie.
3. Dans **Datalogger**, les valeurs par defaut sont **60 s**, **120 mesures
   maximum** et un **cycle de 120 minutes**. Intervalle, Max mesures et
   Cycle (min) sont reglables ; les modifications s'appliquent au prochain ON.
4. **Session ON/OFF** lance la premiere acquisition immediatement sur un
   journal vide. La session se repete automatiquement : a l'echeance, ou
   lorsqu'une prochaine mesure depasserait le maximum, le journal est remis
   a zero puis une nouvelle acquisition commence apres verification.
   L'arret termine l'operation deja engagee, sans relancer de cycle.
   Le compteur avance apres commit et verification physique, y compris
   pour un record contenant une erreur capteur.
5. **Lire EEPROM** parcourt les records avec RA7/RA6. La lecture est refusee
   pendant une session. Apres reset, les records se relisent sans nouvelle acquisition.
6. **Clear EEPROM** demande une confirmation : RC0 efface, RC1 annule.
   Cet effacement physique manuel reste soumis a confirmation et arrete
   la repetition automatique. Une purge automatique en cours doit finir
   avant qu'un Clear physique puisse etre demande.

Sur journal non vide, ON reprend avec le meme intervalle que celui enregistre ;
si la cadence est differente, remettre l'ancien intervalle ou effectuer un
Clear confirme. Le delai du cycle repart a chaque activation ON. Apres reset
de la carte, le menu reste OFF et les donnees sont conservees jusqu'a ON.
Les anciens formats M4 et DL demandent toujours un Clear explicite.

A 60 s / 120 mesures / 120 min, les demandes vont de la minute 0 a la
minute 119 ; la purge commence a la minute 120. Une operation engagee peut
retarder cette purge et le nouveau cycle commence une fois celle-ci verifiee.
Il n'y a ni rattrapage en rafale, ni acquisition pendant la purge. Les delais
reposent sur l'horloge monotone, independamment d'un reglage de la RTC.

La purge automatique est **logique** : elle commet un nouvel entete vide,
verifie chaque octet ecrit puis invalide et relit l'ancien entete. Les anciens
records deviennent inaccessibles ; leurs octets sont remplaces progressivement.
Elle demande **18 ecritures et 18 lectures**, contre 514 de chaque pour
le Clear physique de 512 octets. Une erreur de stockage suspend la session
avec un statut visible et ne declenche aucune nouvelle acquisition.

## Architecture et configuration

- `group_sensors.c` : transactions RTC/BMP280/SHT30 du groupe, decoupees en etapes.
- `sensor_codec.c` : BCD, CRC, compensation et conversion des formats natifs.
- `acquisition_drivers.c` : adaptateurs vers les types communs. Remplacer le materiel
  en injectant une table statique avec `Acquisition_InitWithDrivers()`.
- `acquisition.c` : sequence RTC -> pression -> humidite, cache complet et
  resultat consommable une fois. Le LCD consulte le cache sans consommer.
- `datalogger.c` : stockage indexe, deux entetes alternes, Clear et purge logique verifies.
  `DL_InitWithBackend()` accepte une autre taille de memoire et des callbacks
  lecture/ecriture. La table doit rester valide pendant toute l'utilisation.
- `session.c` : mode ponctuel et cycles automatiques, parametres a l'execution,
  horloge monotone injectable. Une modification de la RTC ne change pas les delais.
- `platform_time.c` : Timer0 a 1 ms et unique interruption du firmware.
- `i2c_bus.c` : transaction I2C2 cooperative, timeout reel et reprise apres erreur.
- `main.c` : menu, boutons, affichage et arbitrage des consommateurs.

Les adresses des capteurs et les delais sont dans `config.h`. Le BMP280
est recherche a 0x76 puis 0x77. RC4 reste une entree pour le SPI de l'EEPROM.
Aucun malloc, generateur aleatoire ou mock n'est compile dans le firmware.

## Donnees UART pour les applications

UART1 recoit maintenant les commandes **LIVE**, **STATUS** et **DUMP** a
9600 bauds, 8N1, sans controle de flux (RC6 TX, RC7 RX). Les reponses sont
des objets JSON Lines versionnes, avec identifiant de requete et unites
entieres explicites. Le contrat complet, les exemples et les regles de
reception sont dans **PROTOCOLE_UART.md** pour les developpeurs des applis.

`uart1.c` tamponne la reception par l'interruption existante ;
`serial_protocol.c` emet progressivement sans charger tout le journal en RAM.
Un export lit physiquement les records et differe les nouveaux enregistrements,
Clear et purges pour conserver un historique coherent. A la fin, ou apres
180 secondes maximum, le journal est libere et la session peut reprendre.
LIVE lit le cache existant sans demander une acquisition supplementaire.
Les erreurs capteur sont transmises avec des valeurs null, jamais de faux zeros.
Le Bluetooth n'est pas configure ici ; le transport du protocole est injectable.

## Format EEPROM v0.4

| Zone | Contenu |
|---|---|
| 0-15 | Entete A |
| 16-31 | Entete B |
| 32-511 | 120 records de 4 octets |

Chaque record contient : temperature SHT30 entiere signee, humidite entiere,
pression hPa moins **850**, puis code `ST_*`. Exemple : 24 C / 65 % / 1013 hPa
donne **24, 65, 163, 0**. La temperature est tronquee vers zero.
La pression representable va de 850 a 1105 hPa. Un resultat non representable
ou une erreur capteur produit trois zeros et son code d'erreur ; ces zeros
ne sont pas des mesures exploitables. Une temperature SHT30 de 128 a 130 C
est donc codee comme erreur dans ce format compact.

Un entete contient D4, version 4, sequence, nombre de records, intervalle,
timestamp initial, CRC16 et marqueur A5. L'append invalide l'entete cible,
ecrit puis relit le nouveau record, prepare/verifie l'entete puis commet son
marqueur. L'autre entete reste disponible jusqu'au commit. Une coupure entre
operations laisse les anciens records commis accessibles. Si le dernier
entete est corrompu, le precedent peut restaurer un record de moins.

Le CRC protege les **entetes**, pas le contenu individuel des records.
L'intervalle est une consigne ; aucun horodatage individuel n'est conserve.
Si la premiere acquisition echoue, le timestamp initial vaut zero.
Ne pas deduire des horodatages exacts si les acquisitions ont ete retardees.

## Fin de lecture I2C

En cas d'erreur sur l'ecran SHT/BMP, la premiere ligne designe maintenant
le pilote en echec : RTC, BMP280 ou SHT30. La seconde indique l'adresse
I2C sur 7 bits, R/W, et le motif NACK, COL, BUF-RX, BUF-TX ou DELAI.
Exemple de diagnostic : BMP280 ST:4 / I2C 76W NACK. Ce texte identifie
un echec de transaction ; il ne prouve pas a lui seul une panne de cablage.
Un timeout de conversion reste distingue d'une ancienne erreur du bus.

Dans Lire EEPROM, '#n mesure ST:x' signifie qu'un record a bien ete lu mais
contient une erreur d'acquisition. 'EEPROM ST:x' signifie que la lecture
elle-meme a echoue. RC0 relance alors la relecture du meme index ; il ne
remplace pas un ancien record d'erreur par une nouvelle acquisition.

Sur le PIC18F26K83, le NACK final emis par le maitre lors d'une reception
normale leve aussi NACKIF (datasheet, figure 33-20). Le pilote accepte ce
NACK seulement si tous les octets sont recus, ou si le dernier reste a
copier, et si I2C2CNT vaut zero. Il attend toujours le STOP. Un refus
d'adresse, un octet manquant ou une erreur de buffer reste une erreur.
Le compteur est relu apres detection de NACKIF : il ne faut pas associer
un ancien compteur non nul a un NACK qui vient d'apparaitre. Un test force
la fin de reception entre les lectures des drapeaux et couvre cette course.

Les anciens records contenant ST:4 restent des records d'erreur. Apres
recompilation et programmation du correctif, consulter d'abord SHT/BMP.
Pour un nouvel essai du datalogger, effacer le journal de test via la
confirmation Clear, lancer une session, puis ouvrir Lire EEPROM.

## Verification sur PC

Sous Windows avec Visual Studio C++ Build Tools et le Windows SDK :

```powershell
.\tests\run_tests.ps1
```

Le script detecte MSVC, compile en C11 avec avertissements traites en erreurs,
puis execute neuf suites : record, acquisition, storage, sensor_codec,
integration, ui, i2c_bus, uart1 et serial_protocol. Chaque executable est limite a 30 secondes.
Une suite seule : `.\tests\run_tests.ps1 -Suite integration`.

Les doublures restent dans `tests/`. Le test d'integration execute les
pilotes adaptes, l'API centrale, la session et le stockage reels ; seuls le
bus electrique et l'EEPROM physique sont remplaces par des dispositifs en RAM.
Il valide six enregistrements et leur relecture, plusieurs cycles avec purge,
les formats du groupe, les erreurs/reprises, l'adresse BMP alternative et le reglage RTC.

Les tests du journal couvrent la capacite, un append interrompu a chacune
de ses 42 operations EEPROM, les 1029 positions de reset du Clear, une panne
a chacun des 1028 acces du Clear et un mauvais octet a chacune de ses
514 verifications. La purge logique couvre les 37 positions de coupure, les
36 acces en panne, toutes ses lectures de verification et le bouclage de la
sequence d'entetes. Les sessions testent le cycle de deux heures, une memoire
plus petite, l'arret pendant la purge, les erreurs et le debordement du timer.
Les transactions I2C ont leurs tests de STOP, NACK,
collision, timeout et debordement de l'horloge.

## Compilation PIC et essais physiques

Ouvrir le projet dans MPLAB X : les sources et headers sont deja references.
Une seule fonction main et une seule routine d'interruption sont presentes.

```powershell
.\build_firmware.ps1 -SyntaxOnly
.\build_firmware.ps1
```

La premiere commande compile les 15 fichiers C pour le PIC18F26K83, sans
liaison. La seconde tente de produire `dist/integration/station_meteo.hex`.
La chaine XC8 4.00 disponible dans cette session s'arrete pendant la generation
du code final, egalement avec un programme minimal. Aucun nouveau .hex
n'est donc presente comme valide. Les anciens .hex des repertoires build/dist
ne correspondent pas a cette integration.

Le fichier `TESTS_CARTE.md` donne le protocole de validation physique.
Les conversions et attentes I2C des capteurs sont cooperatives. Les primitives
SPI et LCD du TP conservent de courtes attentes bloquantes : le firmware
n'est pas entierement non bloquant. Le LCD n'est pas rafraichi pendant une
transaction I2C active. Valider le cablage, les trames et les durees reelles
sur la carte ; une simulation ne valide pas les niveaux electriques ni une
coupure au milieu de la programmation physique d'un octet.


## Mise a jour UART du ZIP (18 decembre 2026)

Le fichier de projet et les regles Makefile incluent les 15 sources.
Le ZIP de livraison contient les sources, pas un ancien .hex. Fermer MPLAB,
sauvegarder le projet original et extraire le dossier a la place voulue.
Rouvrir le dossier .X dans MPLAB, verifier le PIC18F26K83 et XC8 4.00,
puis Clean and Build Project. Programmer uniquement le nouveau binaire.
Les commandes UART sont detaillees dans PROTOCOLE_UART.md.

Le test sur PC Windows reste `powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1`.
Sous Linux, `python3 tests/run_tests_linux.py`. Les preuves de test simule
et les limites sont dans VALIDATION.txt et tests/validation-linux.log.
L'application PC compatible est MeteoStation Studio v0.3 (JSON Lines v1).
