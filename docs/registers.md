# Carte des registres Modbus / Modbus register map

Observé sur une **Celia** (carte LX0320, The Mind), via le mode exploration (lecture FC03 seule).
Les valeurs sont des registres 16 bits big-endian. *Observed on a Celia stove (read-only FC03).*

Légende / legend : ✅ confirmé (recoupé avec la télécommande, l'app ou le cloud) · 🟡 probable · ❔ à confirmer.

## Identification

| Registre | Contenu | Statut |
| --- | --- | --- |
| `0x000A` (8) | Numéro de série carte mère (texte) | ✅ |
| `0x0012` (8) | Nom carte mère (texte, ex. `LX0320 2.0`) | ✅ |
| `0x001A`–`0x0039` | Bootloader / application et versions (texte) | ✅ |
| `0x0044`, `0x0064` | Module de connexion : nom, version | ✅ |
| `0x0076`, `0x0096` | Interface locale : nom, version | ✅ |
| `0x0206`, `0x0226` | Module radio : nom, version | ✅ |
| `0x0238`, `0x0258` | Panneau de commande : nom, version | ✅ |
| `0x02FE` (octet bas) | Révision matérielle carte mère (dixièmes) | ✅ |
| `0x061F` | Code base de données | ✅ |

## État de fonctionnement

| Registre | Contenu | Statut |
| --- | --- | --- |
| `0x02BB` | Température fumées mesurée (dixièmes de °C) | ✅ |
| `0x02BC` | Température fumées visée (dixièmes) : P1 150,0 · P2 172,5 · P3 195,0 · P5 240,0 ; 0 à l'arrêt | ✅ |
| `0x02C6` / `0x02C7` | Extracteur : vitesse visée / mesurée (tr/min) : P1 ~1 450 · P2 ~1 780 · P3 ~1 970 · allumage ~2 090 · extinction 1 000 | ✅ |
| `0x02B2` / `0x02B7` | Sonde ambiante NTC 1 du poêle / carte électronique (dixièmes) : ~30 °C / ~50 °C en chauffe, retour vers l'ambiante à l'arrêt | 🟡 |
| `0x02F4` | Bit `0x0040` = AirKare actif | ✅ |
| `0x02AA` | Panneau de secours ; bits 12-13 = état Wi-Fi (et non l'état de chauffe) | 🟡 |
| `0x02E4` | Phase (octet bas) / sous-phase (octet haut) | ✅ |
| `0x02E5` | Détail (octet bas) / état (octet haut) | ✅ |
| `0x02E6` | Sous-état / alarme brute | ✅ |
| `0x02E7` (octet bas) | **Puissance réellement appliquée** (1–5) | ✅ |
| `0x02E9` | Température ambiante (dixièmes de °C) | ✅ |
| `0x02FC` | Heure de début du standby | 🟡 |
| `0x0316`–`0x0319` | Horloge du poêle (format ci-dessous, « Horloge du poêle ») | ✅ |

## Commandes

| Registre | Contenu | Statut |
| --- | --- | --- |
| `0x031C` | Registre de commande partagé : bit 0 = marche/arrêt, bit 10 (`0x0400`) = AirKare. Écrit en lecture-modification-écriture, un seul bit à la fois. | ✅ |

## Compteurs

| Registre | Contenu | Statut |
| --- | --- | --- |
| `0x0334` | Nombre d'allumages | ✅ |
| `0x0335`–`0x0339` | Heures de fonctionnement P1 à P5 | ✅ |

## Historique d'alarmes

| Registre | Contenu | Statut |
| --- | --- | --- |
| `0x033A` | Octet haut : index de la prochaine case libre (0–99) ; octet bas : nombre d'alarmes enregistrées | ✅ |
| `0x033C` + 4×n | Case n (0–99) : horodatage UNIX UTC (mot bas, mot haut), code d'alarme, `0x00FF` | ✅ |

Exemple : `52FD 6A02 0015 00FF` → code 21 (coupure de courant) le 2026-05-11 22:06:53 UTC.

## Réglages utilisateur

| Registre | Contenu | Statut |
| --- | --- | --- |
| `0x0525` | Consigne de température | ✅ |
| `0x052C` | Standby activé / désactivé | ✅ |
| `0x052D` | Délai de standby (secondes) — 300 = décompte de la télécommande | ✅ |
| `0x0546` (octet haut) | Q.té granulé (menu 1111), % signé : BAS -15 · MOYEN 0 · HAUT +15 (probable) | ✅ |
| `0x0548` (octet bas) | Configuration ventilateurs (voir README d'origine) | ✅ |
| `0x052A` | Ventilateurs 3 / 2 (octet haut / bas) : 0 = arrêt (canalisation coupée), 1–5 = 20–100 %, 6 = auto | ✅ |
| `0x0579` | Hystérésis ambiante (dixièmes, 10 = 1,0 °C), nommée ainsi dans l'appli Service | ✅ |

## Menu technique (lecture seule)

| Registre | Réglage télécommande | Valeur Celia |
| --- | --- | --- |
| `0x057D` | T° fumée vent1 ON (dixièmes) | 110 °C |
| `0x057E` | Hystérésis vent1 (dixièmes) | 30 °C |
| `0x057F` | T° fum. vent2-3 ON (dixièmes) | 120 °C |
| `0x0580` | Hystérésis vent 2-3 (dixièmes) | 20 °C |
| `0x0581` | Durée nettoyage initial (s) | 30 |
| `0x0582` | Durée charge pellets (s) | 140 |
| `0x0583` | Durée charge supplémentaire (s) | 90 |
| `0x0584` | t CHARGE MAN (s) | 170 |
| `0x0585` | Attente flamme (s) | 50 |
| `0x0586` | Nettoyage chaud Leonardo (adim) | 180 |
| `0x0587` | Extracteur nettoyage chaud (rpm) | 2500 |
| `0x0588` | ? (écran non photographié) | 50 |
| `0x0589` | Nettoyage initial Leonardo (adim) | 165 |
| `0x058A` | Extracteur nettoyage initial (rpm) | 2500 |
| `0x058B` | ? (écran non photographié) | 0xFF32 |
| `0x058C` | Durée allumage 1 (s) | 480 |
| `0x058D` | Durée allumage 2 (s) | 600 |
| `0x058E` | Leonardo allumage 1 (adim) | 220 |
| `0x058F` | Leonardo allumage 2 (adim) | 172 |
| `0x0590` | Extracteur allumage 1 (rpm) | 2100 |
| `0x0591` | Extracteur allumage 2 (rpm) | 1800 |
| `0x0593` | RPM vis allumage | 1500 |
| `0x0594` | DT allumage (dixièmes) | 10 °C |
| `0x0595` | T° fumées ON (dixièmes) | 70 °C |
| `0x0596` | Durée warmup (s) | 240 |
| `0x0597` | RPM vis warmup | 1000 |
| `0x0598` | Leonardo warmup (adim) | 170 |
| `0x0599` | RPM extracteur warmup | 2000 |
| `0x059B` | Fréquence nettoyage P3-5 (min) | 20 |
| `0x059C` | Fréquence nettoyage P1-2 (min) | 25 |
| `0x059D` | Durée nettoyage P3-5 (s) | 20 |
| `0x059E` | Durée nettoyage P1-2 (s) | 20 |
| `0x059F` | RPM nettoyage P3-5 | 2500 |
| `0x05A0` | RPM nettoyage P1-2 | 2500 |
| `0x05A2` | Vis nettoyage P3-5 (rpm) | 0 |
| `0x05A3` | Vis nettoyage P1-2 (rpm) | 0 |
| `0x05A4` | RPM extracteur extinction | 2500 |
| `0x05A5` | RPM extinction limite | 1000 |
| `0x05A7` | Durée extinction (s) | 500 |
| `0x05A8` | T° fumées OFF (dixièmes) | 80 °C |
| `0x05A9` | RPM extracteur refroidissement | 1000 |
| `0x05B2` / `0x05AD` | T° fumées P.MIN / P.MAX (dixièmes) | 150 / 240 °C |
| `0x05AC` | Extracteur bois P.MAX (rpm), sans objet sur un poêle à pellets | 1500 |
| `0x05AE` | Leonardo P.MAX (adim) | 148 |
| `0x05B3` | Leonardo P.MIN (adim) | 120 |
| `0x05B5`–`0x05B7` (octets, bas puis haut) | Ventilateur 1 front V1→V5, % | 25 / 30 / 45 / 75 / 100 |
| `0x05B7` haut → `0x05B9` | Ventilateur 2 canal V1→V5, % | 20 / 30 / 45 / 60 / 100 |
| `0x05BA`–`0x05BC` bas | Ventilateur 3 canal V1→V5, % | 65 / 70 / 75 / 85 / 100 |
| `0x05BD` | Extraction d'urgence P1 (octet bas) / P2 (octet haut), % | 40 / 41 |
| `0x05BE` | Extraction d'urgence P3 (octet bas) / P4 (octet haut), % | 42 / 44 |
| `0x05BF` | Extraction d'urgence P5 (octet bas), % | 46 |

Octets regroupés : lecture octet bas puis octet haut, dans l'ordre du menu. `0x05BC` octet haut = EXTR. EN URGENCE
(0 = OFF) 🟡.

| Registre | Écran | Valeur |
| --- | --- | --- |
| `0x05AF` | RPM EXTR. P.MAX | 1800 ✅ |
| `0x05AB` | RPM VIS P.MAX | 2200 ✅ |
| `0x05B0` / `0x05B1` | RPM EXTR P.MIN / RPM VIS P.MIN (ordre exact à confirmer) | 1000 / 1000 🟡 |
| `0x0578` | 2 octets à 1 : probablement LEONARDO ON + AUTOREGULATION ON | 🟡 |

Écrans sans registre identifié : ANTI-BLOC.EXTR. (OFF), REGENERATION (OFF), EKLEANER (OFF), FONCTION AIRKARE
(GRANDE), CAPTEUR PELLET (OFF), NOMBRE VENTILO (2), RESET AIRKARE (action, pas de valeur). Les ON/OFF ne suivent
pas l'ordre du menu : ils sont stockés ailleurs (bits). Valeurs sans écran (réglages internes) : `0x0588` (50),
`0x05B2` (1500), `0x05B4` (1000), `0x0592` / `0x05A1` (0x3232), `0x058B` / `0x059A` / `0x05AA` (0xFFxx), `0x05A6`.

## Paramètres techniques

| Registre | Contenu | Statut |
| --- | --- | --- |
| `0x0570`–`0x05AF` | Bloc des paramètres techniques (menu installateur) | 🟡 — **jamais écrit par ce firmware** |

## Recherches en cours

- **Hystérésis de standby** (mesurée sur Celia, consigne 23,0) : arrêt quand l'ambiante dépasse la consigne pendant le
  délai de standby ; redémarrage à 21,9 °C, soit sous consigne − 1,0 °C. Aucun réglage dans les menus : valeur fixe.
- Vitesse extracteur vs vis sans fin (tr/min) : à recouper avec les écrans d'info de la télécommande.

**Comment contribuer :** active le mode exploration, note l'heure, change **un seul** réglage à la télécommande,
attends une passe complète (~45 min) et compare l'historique des capteurs « Exploration 0xXXXX ». Ouvre une issue
avec le modèle du poêle, le réglage modifié (avant → après) et le bloc qui a changé.

## Live (v3.3.1)

| Registre | Signification | Statut |
| --- | --- | --- |
| `0x02C3` | Motoréducteur consigne (rpm) | ✅ |
| `0x02C4` | Motoréducteur mesure instantanée (rpm, par impulsions 0–~2800 ; vidéo télécommande 23/11 18:14) | ✅ |
| `0x02BF` | Leonardo consigne | ✅ |
| `0x02D9` | Leonardo mesure (123 = consigne 123, 23/11 18:07) | ✅ |

## Entretien (reset « RESET HEURES », menu 6446, 27/11/2026 ~16:16)

| Registre | Avant reset | Après | Interprétation |
| --- | --- | --- | --- |
| `0x0624` | 234 | 0 | 🟡 compteur depuis entretien (P1 ?) |
| `0x0625` | 389 | 0 | 🟡 (P2 ?) |
| `0x0626` | 861 | 0 | 🟡 (P3 ?) |
| `0x0627` | 280 | 0 | 🟡 (P4 ?) |
| `0x0628` | 0x0101 (257) | 0 | 🟡 (P5 ? ou 2 octets) |
| Warning flags bit `0x00010000` | 1 | 0 | ✅ alerte « clé entretien » de la télécommande |

Somme avant reset : 2 021. Heures totales et allumages inchangés (3 178 h, 1 584).
À confirmer : ces registres doivent remonter au rythme des heures par puissance.

## Chrono du poêle (décodé le 28/11/2026, v3.4.0)

Vérifié contre les photos de la télécommande The Mind (lundi, mercredi, samedi modifié, test 03:00).
C'est **le poêle** qui applique le chrono : avec la télécommande sans piles, la consigne est passée
de 19,0 à 21,0 °C au créneau de 18:30.

| Registre | Contenu | Statut |
|---|---|---|
| `0x04CC` | T1 (dixièmes de °C) — 190 = 19,0 °C | ✅ |
| `0x04CD` | T2 (dixièmes de °C) — 210 = 21,0 °C | ✅ |
| `0x04CE`–`0x04F7` | Semaine A : 7 jours × 6 registres, lundi d'abord | ✅ |
| `0x04F8`–`0x0521` | Semaine B : copie exacte de A, réécrite en même temps | ✅ |
| `0x0522` | Chrono ON/OFF (octet bas) — interrupteur « Chrono » | ✅ |
| `0x0525` | Consigne : remplacée par T1/T2 par le poêle quand le chrono tourne | ✅ |
| `0x026B`–`0x0271` | Copie du jour en cours (zone live), remplie à l'activation | 🟡 |
| `0x0273`, `0x028F`, `0x02F4` | Changent à l'activation du chrono (état live) | 🟡 |

Codage d'un jour : 48 demi-heures de 2 bits (1 = T1, 2 = T2). Dans un jour, chaque registre se lit
**octet bas d'abord**, et dans chaque octet la **paire de poids faible d'abord** (00:00 = bits 0-1 de
l'octet bas du premier registre). Exemple : `0x04CE = 0xA555` → T2 de 03:00 à 04:00 le lundi.

Écriture (v3.4.0) : FC06 registre par registre, jour complet dans A puis B, puis relecture complète.

### Horloge du poêle (28/11/2026)

- Le texte de l'écran est recopié en ASCII (mots à octets inversés) dans `0x0273`–`0x027F`
  (« 21.0 21.0 17:36 »). Il suit les menus de la télécommande : à ne lire que s'il ressemble à HH:MM.
- **Horloge (RTC), confirmée le 23/12/2026** (heure avancée de 10 min à la télécommande, puis
  relue) : `0x0316` = mois (octet haut) / jour (octet bas), `0x0317` = année, `0x0318` = minutes
  (octet haut) / heures (octet bas), `0x0319` = jour de la semaine (octet haut, lundi = 0) /
  secondes (octet bas). Exemple : `0C17 07EA 3914 0222` = mercredi 23/12/2026 20:57:34.
  **Écriture confirmée le 24/12/2026 (v3.4.7)**, trame relevée dans The Mind 1.3.6 : un seul FC16 de
  5 registres `0x0316`–`0x031A`, le dernier = `0x0100` (« heure configurée »). Sans ce 5e registre,
  le poêle acquitte mais garde son heure (testé en 4 × FC06 et en FC16 de 4 registres).
  Synchro web : l'appli écrit `0x0538` = 0/1 (non testé).
- `0x02CE` : 8 → 0 quand « SYNCHRO WEB » passe sur OFF — observé deux fois (28/11 et 23/12/2026),
  mais l'appli Service nomme ce registre « LED » : simple corrélation. Le réglage est `0x0538`.

## Température ambiante et télécommande (relevé dans Edilkamin Service 2.4.260529, non testé en écriture)

Noms issus des informations de débogage de l'appli (registre = décalage en octets / 2 ; décalage pair = octet BAS, impair = octet HAUT,
vérifié avec l'horloge : jour bas / mois haut).

| Registre | Contenu | Remarque |
|---|---|---|
| `0x0267` | batterie télécommande, V ×10 | |
| `0x0268` | température « PC », °C ×10 | jamais utilisé par l'appli ; rôle réel inconnu |
| `0x0269` | température lue par la télécommande, °C ×10 | |
| `0x028E` | intervalle d'envoi radio de la température, min | |
| `0x02E9`–`0x02EB` | températures ambiantes 1 à 3 retenues, °C ×10 | |
| `0x02F7` | dispositifs présents (télécommande, appli, PC, sondes sans fil 1 à 3…) | |
| `0x0549` (octet bas) | entrée ambiante 1 : 0 aucune, 1 sonde, 2 thermostat | paramètre installateur ; ordre d'après la liste de l'appli |
| `0x052B` (octet haut) | passage automatique à l'heure d'été | |
| `0x0538` (octet bas) | heure depuis le web | |
| `0x0579` | hystérésis ambiante, °C ×10 | paramètre CAT, lecture seule |
| `0x06EA`–`0x06F0` | sonde sans fil 1 : intervalle, compteur, température °C ×10, CO2 ppm, humidité, batterie, flags | sondes 2 et 3 à `0x06FF` et `0x0714` |
| `0x0297` | puissance du signal de la télécommande | |
| `0x02C2` | entrées : bit 3 contact domotique, bit 8 thermostat ambiant 1, bit 7 capteur pellets | état du contact |
| `0x02EC` / `0x02ED` | autonomie pellets (s) / heures avant entretien | |
| `0x02F2` bit 4 | demande de chaleur ambiante | |
| `0x02FD` | temps avant nettoyage du brasier (s) | |
| `0x0537` | correction de la sonde de la télécommande, °C ×10 | |
| `0x0557` (octet haut) | puissance maximale en automatique | paramètre installateur |

### Ajouts de la v3.5.0 (lecture seule)

| Registre | Contenu | Statut |
|---|---|---|
| `0x02F2` bit 4 | demande de chaleur : `03D0` en chauffe, `00C0` / `0040` au repos (10 jours de relevés) | ✅ |
| `0x02FD` | temps avant nettoyage du brasier, 1 439 s au plus relevé, 0 à l'arrêt | ✅ |
| `0x02C9` / `0x02CA` | ventilateurs 1 / 2 en direct, % : mêmes valeurs que les V1 à V5 du menu technique | 🟡 |
| `0x02C2` bit 3 | contact domotique | 🟡 |
| `0x0549` (octet bas) | entrée ambiante : 1 = sonde sur la Celia | 🟡 |
| `0x052E` (octet bas) | capteur de pellets **désactivé** (l'appli stocke l'inverse du menu) | 🟡 |
| `0x031B` | Easy Timer, minutes (`tempoEasyCrono_min`), 0 si inutilisé | 🟡 |

### Ajouts de la v3.6.0 (lecture seule)

Noms, octets et bits tirés de la structure `shared_data_t` de l'appli Edilkamin Service 2.4.260529, puis
comparés aux relevés complets d'une Celia. 🟡 = valeur plausible, pas encore comparée à l'écran.

| Registre | Contenu | Statut |
|---|---|---|
| `0x027E` / `0x0286` | texte affiché par la télécommande, 2 lignes de 16 caractères (`EXTINCTION`) | ✅ |
| `0x0295` | consigne affichée, °C ×10 | ✅ |
| `0x0272` bit 6, `0x0293` bits 2 et 3 | icônes allumage, standby barré, standby allumé | 🟡 |
| `0x02F4` | bits : 5 Relax, 6 Airkare, 8 Easy Timer, 10 fumées chaudes, 11 nettoyage, 12 carte chaude, 13 fusibles | 🟡 |
| `0x02F5` | bits : 3 défaut Leonardo, 4 température ambiante manquante | 🟡 |
| `0x02F2` bit 12 | extinction pour nettoyage | 🟡 |
| `0x02F6` / `0x02FC` / `0x02EC` | durée du cycle, entrée en standby, autonomie pellets (s) | 🟡 |
| `0x02F7` | bits : 0 télécommande, 1 appli, 2 PC, 3 à 5 sondes sans fil, 6 panneau de secours | 🟡 |
| `0x02CD` bit 1 | bougie d'allumage | 🟡 |
| `0x02C5` / `0x02C8` | commande du motoréducteur / de l'extracteur, % ×10 | 🟡 |
| `0x02B7`, `0x02D8`, `0x02DD` | température carte °C ×10, pression d'air Pa, fréquence secteur Hz ×10 | 🟡 |
| `0x02C2` bits 0 et 1 | contacts thermostat pellets et pressostat fumées, sens non vérifié | ❔ |
| `0x0522` (octet haut) | mode du chrono : 0 température ; 1 puissance (déduit) | 🟡 |
| `0x0523` (octet bas) | langue : IT, FR, ES, EN, PT, DA, NL, DE, HU, PL (0 à 9) | ✅ FR |
| `0x0524` (octet bas), `0x0531` (octet bas) | 0 = °C, 1 = °F ; 0 = 24 h, 1 = 12 h | 🟡 |
| `0x0534` | correction de la sonde du poêle, °C ×10 | 🟡 |
| `0x0526` / `0x0527` | consignes des zones 2 et 3 | 🟡 |
| `0x0546` (octet bas) | type de flamme, % signé : −15 Eco, 0 Standard, 15 Plus, 30 / 40 / 50 / 60 Plus 1 à 4 | 🟡 |
| `0x0547` | octet bas : capteur de pellets installé ; octet haut : Airkare 0 petit, 1 grand, 2 sans | 🟡 |
| `0x0548` (octet bas) | nombre de ventilateurs | ✅ |
| `0x0549` (octet haut), `0x054A` (octet bas) | entrées ambiantes 2 et 3 | 🟡 |
| `0x054B` | octets bas / haut : canalisations 2 / 3 | 🟡 |
| `0x054C` (octet haut), `0x054D` | antigel et sa consigne | 🟡 |
| `0x0552` (octet haut) | synchronisation du chrono des zones | 🟡 |
| `0x0578` (octet bas) | Leonardo activé | 🟡 |
| `0x05EE`, `0x05EF` (octet haut), `0x05F0` | intervalle d'entretien (h), puissance et durée Relax | 🟡 |
| `0x063D` / `0x063E` | coupures de courant, heures Airkare | 🟡 |

**Lectures groupées** : hors textes des cartes, tout est lu par blocs de 16 registres au plus
(`Diagnostics::blocks`, 17 lectures). Une lecture sans réponse garde les dernières valeurs 15 min au plus ;
un refus du poêle les masque tout de suite.

Volontairement non publiés : `0x06C8`–`0x06E7` (nom et mot de passe Wi-Fi), adresses MAC (`0x02A4`–`0x02A9`).
Bits de commande `0x031C` et `0x0322` : jamais écrits en dehors des commandes déjà prévues.

`0x04F8`–`0x0521` (« semaine B ») est nommé programme de **puissance** (mode manuel) dans l'appli Service.

`0x052B` : octet bas = Relax, octet haut = heure d'été automatique. Avant la v3.4.8, le bouton Relax écrivait les
deux octets. Réglages modifiables depuis la v3.4.8 : liste fermée dans `src/UserSettings.h`, relus après écriture.
