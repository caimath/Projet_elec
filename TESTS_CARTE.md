# Verification sur carte

Le firmware integre doit d'abord etre lie et programme dans MPLAB X.
Aucun test physique n'a ete execute pendant cette integration.

| Etape | Manipulation | Resultat attendu |
|---|---|---|
| Demarrage | Reset, aucune touche | Menu disponible, aucune session automatique |
| RTC | RTC -> OK, regler date/heure UTC | Valeurs relues ; date impossible refusee |
| Capteurs | SHT/BMP, faire varier doucement temperature/humidite | Valeurs actualisees au repos |
| Parametres | Intervalle=5 s, nombre=6 | Valeurs conservees pendant la navigation |
| Depart | Session ON/OFF sur journal vide | Acquisition immediate puis cadence de 5 s |
| Fin | Attendre six enregistrements | OFF, compteur 6, six records accessibles |
| Persistance | Reset puis Lire EEPROM | Les six memes records ; aucune nouvelle acquisition |
| Parcours | RA7/RA6 dans Lire EEPROM | Index 1 a 6, donnees physiques relues |
| Protection | Tenter une nouvelle session sans Clear | ST_INVALID ; records preserves |
| Annulation | Clear EEPROM puis RC1 | Donnees preservees |
| Effacement | Clear EEPROM puis RC0 | Attente, puis ST_OK ; journal vide et LED OFF |
| Nouvelle session | Demarrer apres Clear | Nouveaux records a partir du premier emplacement |
| Arret manuel | Arreter pendant une acquisition/ecriture | Fin de l'append engage, aucun suivant |
| Defaut capteur | Deconnecter un capteur, lancer une demande | Retour en erreur borne ; menu utilisable |
| Reprise capteur | Reconnecter le capteur puis redemander | Nouvelle acquisition possible |
| Ancien format | EEPROM de test contenant M4 ou DL | Ecriture refusee jusqu'a Clear explicite |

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

