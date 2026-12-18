# Verification sur carte

Le firmware integre doit d'abord etre lie et programme dans MPLAB X.
Aucun test physique n'a ete execute pendant cette integration.

| Etape | Manipulation | Resultat attendu |
|---|---|---|
| Demarrage | Reset, aucune touche | Menu disponible, aucune session automatique |
| RTC | RTC -> OK, regler date/heure UTC | Valeurs relues ; date impossible refusee |
| Capteurs | SHT/BMP, faire varier doucement temperature/humidite | Valeurs actualisees au repos |
| Reglages par defaut | Ouvrir les trois reglages | 60 s, maximum 120 mesures, cycle de 120 min |
| Parametres rapides | Intervalle=1 s, maximum=3, cycle=1 min | Valeurs conservees pendant la navigation |
| Depart | Session ON/OFF sur journal vide | Acquisition immediate puis cadence de 1 s |
| Cycles rapides | Attendre plusieurs passages de trois mesures | Toujours ON ; purge avant une quatrieme mesure, compteur repart a 1 |
| Arret et lecture | Session ON/OFF puis Lire EEPROM | OFF, seuls les records du cycle courant sont accessibles |
| Persistance | Reset puis Lire EEPROM | Memes records ; aucune nouvelle acquisition |
| Parcours | RA7/RA6 dans Lire EEPROM | Index du cycle courant, donnees physiques relues |
| Reprise | ON avec le meme intervalle | Compteur conserve, prochaine mesure apres un intervalle |
| Protection cadence | OFF puis modifier l'intervalle et ON | ST_INVALID ; revenir a l'intervalle du journal ou confirmer Clear |
| Annulation | Clear EEPROM puis RC1 | Donnees preservees |
| Effacement | Clear EEPROM puis RC0 | Attente, puis ST_OK ; journal vide et LED OFF |
| Nouvelle session | Demarrer apres Clear | Nouveaux records a partir du premier emplacement |
| Arret manuel | Arreter pendant une acquisition/ecriture | Fin de l'append engage, aucun suivant |
| Arret pendant purge | OFF pendant Effacement | Fin de la purge, aucune reprise automatique |
| Defaut EEPROM | Provoquer une erreur lors de la purge sur materiel de test | Erreur visible, aucune nouvelle acquisition |
| Cycle reel | Revenir a 60 s / 120 mesures / 120 min sur journal vide et ON | 120 mesures de 0 a 119 min ; purge a 120 min, puis reprise |
| Deux cycles reels | Laisser fonctionner au-dela de quatre heures | Compteur reutilise, valeurs du nouveau cycle, aucune saturation |
| Defaut capteur | Deconnecter un capteur, lancer une demande | Retour en erreur borne ; menu utilisable |
| Reprise capteur | Reconnecter le capteur puis redemander | Nouvelle acquisition possible |
| Ancien format | EEPROM de test contenant M4 ou DL | Ecriture refusee jusqu'a Clear explicite |
| UART | Terminal 9600 8N1, LF : STATUS 1 puis LIVE 2 | JSON v1, ids et unites conformes au contrat |
| Export UART | DUMP 3 sur un journal contenant des mesures | begin, records indexes, end avec sent=count |
| Export et purge | DUMP pendant ON, pres d'une echeance | Pas d'effacement ni de nouveau record pendant l'export, reprise ensuite |
| Export et menu | Essayer Clear et Lire EEPROM pendant DUMP | ST_BUSY, export conserve |
| Erreurs UART | Commande inconnue, ligne trop longue, puis STATUS valide | Erreur JSON puis reprise de la reception |

Le contrat de l'application est detaille dans PROTOCOLE_UART.md. UART1
utilise RC6 TX / RC7 RX ; verifier le croisement et les niveaux logiques
avec l'adaptateur USB/UART avant le test physique. Le terminal doit etre
sans echo renvoye a la carte et sans controle de flux.

Utiliser une EEPROM de test sans historique a conserver pour les essais
d'effacement et de coupure. A l'analyseur logique, verifier les broches
I2C2 RB1/RB2, la commande SHT30 24 00, l'alternative BMP 76/77, le STOP
et les acces SPI EEPROM. RC4 doit etre une entree, RC3/RC5 des sorties.
Mesurer aussi la cadence Timer0 de 1 ms : les timeouts et l'anti-rebond en dependent.

Couper puis remettre l'alimentation pendant plusieurs phases d'un append.
Les records deja commis doivent rester lisibles ; le dernier peut etre absent.
Les simulations PC portent sur les frontieres entre operations, et ne prouvent
pas le comportement electrique d'un octet pendant sa programmation.

Les primitives EEPROM du TP gardent des delais fixes et une attente TX bornee.
Verifier leur fonctionnement et les durées sur la carte. Le CRC des entetes
ne protege pas chaque record contre une alteration aleatoire de ses quatre octets.

