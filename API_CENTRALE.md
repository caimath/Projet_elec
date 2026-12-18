# Contrat d'integration

## Acquisition

Le coeur utilise une table statique `Acquisition_Drivers` injectable par
`Acquisition_InitWithDrivers(&table)`. La table doit rester valide.
L'implementation carte par defaut est dans `acquisition_drivers.c`.

| Appel pilote | Contrat |
|---|---|
| Init | Initialisation RAM courte ; ST_OK si interface prete |
| Start | ST_OK accepte, ST_BUSY deja occupe |
| Update | Une etape courte, sans attendre la conversion complete |
| GetResult(out) | ST_BUSY en cours, ST_OK copie et consomme une fois |
| GetResult sans demande | ST_EMPTY |
| out NULL | ST_INVALID, sans consommer |
| Erreur terminale | Consommee une fois ; le pilote devient reutilisable |

Seul un succes modifie `out`. Les valeurs numeriques des codes Status
sont partagees et stockees : ne pas les changer.

| Donnee centrale | Unite |
|---|---|
| DateTime | Date UTC decimale, annee complete 2000-2099 |
| BMP.temperature | int16, centiemes de C |
| BMP.pression | uint16, dixiemes de hPa |
| SHT.temperature | int16, centiemes de C |
| SHT.humidite | uint16, centiemes de % |

Les types natifs du groupe sont renommes GroupRTC_Data, GroupBMP_Data,
GroupSHT_Data pour eviter les collisions de typedefs. L'adaptateur effectue :

| Valeur native | Conversion centrale |
|---|---|
| BMP temperature uint8 | code * 50 - 4000 |
| BMP pression uint8 | (code + 850) * 10 |
| SHT temperature int16 en dixiemes | valeur * 10 |
| SHT humidite uint8 entiere | valeur * 100 |
| RTC year | 2000 + year ; date = jour du mois, day = semaine |

La RTC est lue en une transaction de sept octets, en tenant compte du BCD,
du mode 12/24 h et du bit d'arret. Une RTC arretee demande un reglage explicite.
`RTC_Set()` accepte une demande asynchrone, suivie de `RTC_Update()` et
`RTC_GetSetResult()`. `RTC_Read()` est un alias de consommation du resultat
d'une demande deja lancee. `RTC_GetLatest()` et `RTC_GetTimestamp()` lisent le cache.

`Acquisition_Request()` demande RTC -> BMP -> SHT. Appeler Acquisition_Update
a chaque tour. Le datalogger consomme Acquisition_GetResult pour ses mesures.
Le coordinateur consomme seulement ses propres demandes de rafraichissement.
Le LCD lit Acquisition_GetLatest sans consommation. Une demande/reconfiguration
est refusee tant qu'un resultat ou une erreur precedente reste a consommer.

## Stockage et sessions

`DL_Init()` ne touche pas l'EEPROM. Initialiser le pilote EEPROM separement,
puis demander DL_RequestMount et appeler DL_Update jusqu'a un statut terminal.
Sur un journal vide, le statut de montage est ST_EMPTY, mais GetMetadata
retourne ST_OK avec count=0. GetRecord ne retourne pas de record au montage.

| API | Utilisation |
|---|---|
| DL_InitWithBackend(table) | Taille et callbacks injectables, table persistante |
| DL_RequestRecord | Acquerir puis ajouter un record ; aucun ecrasement |
| DL_RequestReadIndex(i) | Lecture physique du record i, index a partir de zero |
| DL_RequestRead | Lecture du dernier record |
| DL_GetRecord(out) | Observer le resultat, sans consommation |
| DL_GetStatus | Statut global du stockage |
| DL_GetMetadata | Copie des metadonnees montees |
| DL_GetCapacity | (taille-32)/4, limite de 255 records |
| DL_SetInterval(s) | Journal vide et service au repos ; zero = mode manuel |
| DL_RequestClear | Effacement explicite de toute la memoire du backend |
| DL_GetClearResult | Statut conserve jusqu'au Clear suivant ou reset |
| DL_RequestReset | Journal monte et au repos : purge logique durable, sans toucher les records |
| DL_GetResetResult | ST_BUSY puis ST_OK ou erreur, conserve jusqu'a la purge suivante ou reset |
| DL_BeginReadout(out) | Verrou exclusif sur les mutations, metadonnees figees, service au repos |
| DL_EndReadout | Libere le verrou et abandonne une lecture indexee encore engagee |

Le backend effectue au plus un acces par DL_Update. ST_BUSY signifie
operation non effectuee : meme adresse et valeur seront retentees.
Les callbacks ne conservent pas le pointeur de sortie et doivent etre courts.
Une erreur rend le montage invalide : la prochaine operation relit les entetes
pour resoudre un commit physiquement ambigu. Les anciens formats M4/DL
necessitent un Clear explicite avant toute ecriture.

`Session_Init(millis)` injecte l'horloge monotone uint32 en millisecondes.
`Session_Start(&config)` copie l'intervalle et le nombre de records cibles.
Une nouvelle session necessite un journal vide. Premiere demande immediate,
suivantes apres l'intervalle depuis la derniere demande acceptee. Aucun
rattrapage en rafale si une operation depasse l'intervalle. Le compteur
augmente apres verification du commit, egalement pour un record d'erreur capteur.
Une erreur EEPROM arrete la session ; un Stop termine l'append en cours.
Un Clear annule la session et attend les operations engagees avant effacement.

`Session_StartAuto(&config, cycle_s)` active la repetition avec un cycle de
1 a 86400 secondes. Le menu propose la duree en minutes (1 a 1440).
Le nombre configure devient une limite par cycle, bornee par la capacite
du backend. Une fois cette limite atteinte, la purge attend l'echeance du
cycle ou la prochaine mesure due, selon ce qui arrive d'abord. La demande
en cours est toujours terminee avant la purge ; aucune mesure supplementaire
n'est lancee avant son succes et la verification de count=0.

Le mode automatique peut reprendre un journal non vide si son intervalle
correspond. Le compteur est restaure et la prochaine mesure attend un
intervalle ; le delai du cycle recommence a ON. Les parametres sont copies
a Start et ne changent pas en cours de session.

`DL_RequestReset()` commet/verifie un entete de count=0, interval=0 et
timestamp=0, puis invalide/verifie l'ancien entete. Il effectue 36 acces
dont 18 ecritures, sans toucher les records. Avant le commit, une coupure
conserve l'ancien journal ; apres, le journal est vide. En cas d'erreur,
le montage est invalide et aucune reprise automatique n'est autorisee.
Un Clear physique demande pendant la purge retourne ST_BUSY.

Pendant cette purge, l'etat de session est DL_CLEARING. Un Stop termine
la purge avec DL_STOPPING puis reste au repos, sans nouvelle acquisition.
Une erreur de verification ou de stockage passe en DL_ERROR. Le mode
ponctuel `Session_Start()` conserve son comportement initial.

Ordre de boucle : Acquisition_Update, consommation eventuelle du
rafraichissement dont le coordinateur est proprietaire, DL_Update,
SerialProtocol_Update, Session_Update, commandes/menu. Le reglage RTC et le rafraichissement ne
demarrent pas pendant une session. Le menu interdit la lecture pendant une
session et ne redemarre jamais automatiquement apres reset.

Le format EEPROM et le protocole carte sont dans README.md et TESTS_CARTE.md.

## UART structure

`SerialProtocol_Init(millis)` branche UART1. `SerialProtocol_InitWithTransport`
accepte une table persistante read/write injectable, sans dependance au PIC
dans le parseur. Read retourne ST_EMPTY si aucun octet, Write ST_BUSY si
aucun octet n'a pu etre emis ; ST_OK indique exactement un octet traite.
`SerialProtocol_Update(allowExport)` fait des etapes bornees de reception,
emission et lecture. Le drapeau interdit un nouvel export pendant une
operation concurrente du menu. `SerialProtocol_IsExporting()` protege
les commandes de ce menu pendant l'attente et le transfert.

Le debut d'export acquiert le verrou apres un commit engage et laisse un
tour de boucle a la session avant toute lecture indexee. Le resultat d'un
append ne peut donc pas etre remplace par un resultat de lecture avant
consommation par Session_Update. Les mutations retournent ST_BUSY tant
que le verrou est tenu ; aucun nouveau record n'est accepte et une purge
arrivee a echeance attend la fin de l'export. Le timeout libere le verrou
meme si l'UART est bloque. L'envoi n'est pas un ACK de sauvegarde PC.

Les trames, commandes, unites et regles cote application sont fixes dans
PROTOCOLE_UART.md. Le Bluetooth reste a brancher separement.

