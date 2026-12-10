# Schéma électronique complet — Contrôleur TACH Noctua pour Deye SUN-8K-SG05LP1-EU-AM2-P

Ce document décrit l'ensemble du câblage matériel, le dimensionnement des composants, les précautions de sécurité électrique et l'architecture d'isolation temps réel associés au firmware `deye_fan.ino` pour **Wemos D1 Mini V2.3.0 (ESP-12S / ESP8266)**.

---

## 1. Bilan des ventilateurs et du courant disponible

| Paramètre | Canal 1 — 9 cm | Canal 2 — 6 cm |
|---|---|---|
| **Ventilateur d'origine Deye** | NMB `09225VE-12N-CU` (12 V, 0,52 A, **4500 RPM**, 77 CFM) | NMB `06025VE-12N-CL` (12 V, 0,22 A, **7000 RPM**, 27,8 CFM) |
| **Remplacement (×2 en parallèle)** | 2× Noctua `NF-A9-FLX` (12 V, 2× 0,07 A = **0,14 A**, **1600 RPM**, 2× 38 = 76 CFM) | 2× Noctua `NF-A6x25-FLX` (12 V, 2× 0,08 A = **0,16 A**, **3000 RPM**, 2× 11,8 = 23,7 CFM) |
| **Impulsions TACH** | 2 impulsions / tour (collecteur ouvert) | 2 impulsions / tour (collecteur ouvert) |
| **Ratio multiplicateur par défaut** | `4500 / 1600` = **×2,81** | `7000 / 3000` = **×2,33** |
| **Courant Wemos via Buck 5 V (~88 %)** | ~0,045 A moyen à 12 V (pics ~0,13 A absorbés par `C3`) | ~0,045 A moyen à 12 V (pics ~0,13 A absorbés par `C3`) |
| **Courant total max sur le connecteur** | **~0,19 A** (vs 0,52 A d'origine — marge 63 %) | **~0,21 A** (vs 0,22 A d'origine — **reste sous le nominal !**) |

> **Remarque critique sur le rendement de l'alimentation :**  
> Le connecteur 6 cm d'origine est dimensionné pour **0,22 A**. Les deux `NF-A6x25-FLX` consommant déjà **0,16 A**, un régulateur linéaire `LM7805` tirerait ~0,10–0,30 A supplémentaires en 12 V (dépassant le nominal du connecteur 6 cm et dissipant > 1 W en chaleur). Un **convertisseur abaisseur à découpage (Buck DC-DC 5 V)** divise le courant tiré sur le 12 V par ~2,1 et garantit un fonctionnement sûr même si seul le connecteur 6 cm est alimenté.

---

## 2. Architecture globale (synoptique)

```
  ONDULEUR DEYE SUN-8K                         CARTE INTERFACE (WEMOS D1 MINI V2.3.0)                     VENTILATEURS NOCTUA
  ====================                         ======================================                     ===================

  [Connecteur 9 cm]
   +-- +Vfan_9cm --------+-------------------------------------------------------------------------------+--> 2x NF-A9-FLX (+12V Rouge)
   |                     +---> [D1 Schottky] --+                                                         |
   |                                           |                                                         |
   +-- GND --------------+---------------------+---------------------------------------------------------+--> 2x NF-A9-FLX (GND Noir)
   |                     |                     |                                                         |
   +-- TACH_DEYE_9cm <---|---- [Q1 NPN OC] <---[D1/GPIO5]                                                |
                         |                     |    [WEMOS D1 MINI]                                      |
                         |                     +--> [C1/C2] -> [BUCK 5V] -> [C3/C4] -> [5V]              |
                         |                     |                                                         |
  [Connecteur 6 cm]      |                     |    [D5/GPIO14] <--[R1 4k7 + R2 1k + C5]-- TACH_NOCT_9 <-+--- NF-A9 #1 (Jaune)
   +-- +Vfan_6cm --------|----+----------------+                                                         |    NF-A9 #2 (Jaune = NON CONNECTÉ!)
   |                     |    +---> [D2 Schottky]--+                                                     |
   |                     |                     (OU à diodes)                                             +--> 2x NF-A6x25 (+12V Rouge)
   +-- GND --------------+-------------------------------------------------------------------------------+--> 2x NF-A6x25 (GND Noir)
   |                                                                                                     |
   +-- TACH_DEYE_6cm <-------- [Q2 NPN OC] <---[D2/GPIO4]                                                |
                                                    [D6/GPIO12] <--[R3 4k7 + R4 1k + C6]-- TACH_NOCT_6 <-+--- NF-A6 #1 (Jaune)
                                                    [D4/GPIO2]  --> LED intégrée (active BAS)                 NF-A6 #2 (Jaune = NON CONNECTÉ!)
                                                    [D7/GPIO13] --> [R9 330R] -> LED externe (option)
```

---

## 3. Schéma détaillé — Bloc 1 : Alimentation OR-ing + Buck 5 V

```
  DEYE +Vfan_9cm (0..12V) ----+----->|-----+
                              |    D1      |
                              |  1N5819    |     V_OR (5,7V..12,5V)
                              |            +--------+-------+----------+---------------------+
  DEYE +Vfan_6cm (0..12V) ----|----->|-----+        |       |          |     MODULE BUCK     |        5,0 V (ou 5,3 V si D3)
                              |    D2               |       |          |  MP1584EN / MINI360 |     JP1 (ou D3)
                              |  1N5819            === C1  === C2      |     IN+       OUT+  +-----[ o o ]----+--------+----> WEMOS 5V
                              |                    470µF   100nF       |                     |    (retirer    |        |
                              |                    25 V    céram.      |     IN-       OUT-  |    pour USB)  === C3   === C4
                              |                     |       |          +----------+----------+               470µF    100nF
                              |                     |       |                     |                          10 V     céram.
  DEYE GND (9cm & 6cm) -------+---------------------+-------+---------------------+---------------------------+--------+----> WEMOS GND
```

### Explication et points de vigilance alimentation
1. **OU logique à diodes Schottky (`D1`, `D2` = `1N5819`, `SS14` ou `SB140`)** :
   - Si le connecteur 9 cm est à 12 V et le connecteur 6 cm est coupé (0 V) ou régulé à 7 V, seule `D1` conduit : **aucun courant ne peut refluer** dans le régulateur du connecteur 6 cm de l'onduleur, et les ventilateurs 6 cm ne sont pas alimentés par erreur.
   - Dès qu'au moins un des deux connecteurs délivre ≥ 6,0 V, le Wemos est alimenté en continu.
   - La faible chute directe des Schottky (~0,3 V contre ~0,7 V pour une `1N4007`) est précieuse lorsque le Deye fait tourner les ventilateurs à basse tension (6,5–7 V).
2. **Régulateur Buck DC-DC 5 V (`MP1584EN`, `MINI-360` ou `LM2596`)** :
   - **Réglage impératif AU MULTIMÈTRE à `5,00 V` AVANT de raccorder le Wemos !**
   - **Attention Wemos D1 Mini V2.3.0** : le régulateur 3,3 V interne (`RT9013-33GB`) a une limite absolue de **6,0 V** (5,5 V recommandés). Ne jamais alimenter la broche `5V` au-dessus de 5,5 V, ni alimenter directement en 12 V.
   - Les condensateurs **`C1` (470 µF / 25 V)** et **`C3` (470 µF / 10 V Low-ESR)** + céramiques **100 nF (`C2`, `C4`)** absorbent les pointes de courant d'émission WiFi (~300 mA) et assurent le maintien pendant les transitions de tension des ventilateurs.
3. **Cavalier `JP1` (ou diode Schottky `D3` = `1N5819` avec Buck réglé à 5,3 V)** :
   - Sur le Wemos D1 Mini V2.3.0, le port micro-USB possède une diode anti-retour vers le PC, mais il reste recommandé d'ouvrir `JP1` lors du flashage USB pour éviter que le port USB n'alimente la sortie du Buck en sens inverse.
4. **Vérification obligatoire au multimètre avant câblage (onduleur hors tension)** :
   - Vérifier en mode continuité que les broches `GND` des deux connecteurs ventilateur du Deye sont bien reliées entre elles (régulation par le `+12V` *high-side*, standard pour les ventilateurs 3 broches avec retour tach). Si ce n'était pas le cas (régulation *low-side* par la masse), ne pas relier les masses des deux connecteurs directement.

---

## 4. Schéma détaillé — Bloc 2 : Circuits d'entrée (Noctua → ESP8266)

Les ventilateurs Noctua 3 broches (`NF-A9-FLX` et `NF-A6x25-FLX`) possèdent une sortie TACH **collecteur ouvert** (fil **jaune**, broche 3) qui tire la ligne à la masse 2 fois par tour. Ils n'envoient aucune tension 12 V sur ce fil.

```
   CANAL 1 (9 cm)                                          WEMOS D1 MINI
   ==============                                          =============
                                       +3,3V (Wemos)
                                             |
                                           [ R1 ]
                                           4,7 kΩ
                                             |
   Noctua NF-A9 #1 (fil JAUNE) --------------+----[ R2: 1 kΩ ]----+-------> D5 (GPIO14)
   Noctua NF-A9 #2 (fil JAUNE) --- X (ISOLÉ, NON CONNECTÉ !)      |
                                                                 === C5
                                                                 10 nF (optionnel EMI)
                                                                  |
                                                                 GND


   CANAL 2 (6 cm)
   ==============
                                       +3,3V (Wemos)
                                             |
                                           [ R3 ]
                                           4,7 kΩ
                                             |
   Noctua NF-A6 #1 (fil JAUNE) --------------+----[ R4: 1 kΩ ]----+-------> D6 (GPIO12)
   Noctua NF-A6 #2 (fil JAUNE) --- X (ISOLÉ, NON CONNECTÉ !)      |
                                                                 === C6
                                                                 10 nF (optionnel EMI)
                                                                  |
                                                                 GND
```

### Justification du dimensionnement
- **`R1`, `R3` = 4,7 kΩ vers 3,3 V** : courant de tirage à la masse de `3,3 V / 4,7 kΩ = 0,7 mA` (très inférieur au maximum de 5 mA du capteur Hall Noctua), mais ~10× plus robuste face aux perturbations électromagnétiques (EMI) d'un onduleur 8 kW que le pull-up interne de l'ESP8266 (~30–100 kΩ).
- **`R2`, `R4` = 1 kΩ** : limite le courant en cas de fausse manœuvre et forme, avec **`C5`, `C6` = 10 nF** (fortement recommandés dans un onduleur de puissance), un filtre passe-bas à \( f_c \approx \frac{1}{2\pi \cdot 5,7\text{ k}\Omega \cdot 10\text{ nF}} \approx 2,8\text{ kHz} \). Les signaux Noctua (≤ 100 Hz) passent intacts tandis que les parasites de découpage IGBT/MOSFET (dizaines de kHz – MHz) sont supprimés avant d'atteindre la broche GPIO. *(Si vous n'avez pas de condensateurs 10 nF, le montage fonctionne tout de même grâce au filtre logiciel anti-glitch `< 3 ms` dans l'ISR.)*
- **Règle d'or du doublement des ventilateurs** : ne connecter **qu'UN SEUL fil jaune** par canal au Wemos. Relier deux sorties tach de ventilateurs en parallèle crée des collisions d'impulsions et fausse totalement la mesure RPM.
- **Vérification des couleurs/brochage** :
  - Noctua 3 broches (`NF-A9-FLX` / `NF-A6x25-FLX`) : Broche 1 = **Noir (`GND`)**, Broche 2 = **Rouge (`+12V`)**, Broche 3 = **Jaune (`TACH`)**.
  - Vérifier impérativement l'ordre des broches des connecteurs Deye d'origine (souvent JST-XH/PH avec ordre différent des connecteurs PC 3 broches !).

---

## 5. Schéma détaillé — Bloc 3 : Circuits de sortie (ESP8266 → Deye, universel 3,3 V / 5 V / 12 V)

La tension de pull-up interne de l'onduleur Deye sur ses broches `TACH` étant inconnue (3,3 V, 5 V ou 12 V), on reproduit exactement le comportement électrique d'un vrai ventilateur : un **étage NPN en émetteur commun à collecteur ouvert (Open-Collector)**.

```
   CANAL 1 (9 cm)                                                ONDULEUR DEYE
   ==============                                                =============
                                                  (Pull-up interne Deye vers 3,3V / 5V / 12V)
                                                                       :
                                                                    [R_int] (interne Deye)
                                                                       :
                                                                C      :
                                                             +---------+-----> TACH_DEYE_9cm
                                                   Q1      |/
   WEMOS D1 (GPIO5) ----[ R5: 2,2 kΩ ]----+------ 2N2222 --|   (ou 2N3904 / BC547 / BC337)
                                          |          B     |\
                                       [ R6 ]                v E
                                       100 kΩ                 |
                                          |                   |
                                         GND                 GND (commun avec Deye)


   CANAL 2 (6 cm)
   ==============
                                                  (Pull-up interne Deye vers 3,3V / 5V / 12V)
                                                                       :
                                                                    [R_int] (interne Deye)
                                                                       :
                                                                C      :
                                                             +---------+-----> TACH_DEYE_6cm
                                                   Q2      |/
   WEMOS D2 (GPIO4) ----[ R7: 2,2 kΩ ]----+------ 2N2222 --|   (ou 2N3904 / BC547 / BC337)
                                          |          B     |\
                                       [ R8 ]                v E
                                       100 kΩ                 |
                                          |                   |
                                         GND                 GND (commun avec Deye)
```

### Pourquoi ce montage fonctionne sans modification en 3,3 V, 5 V ET 12 V
- **GPIO = `LOW` (0 V)** → Transistor NPN **bloqué** (haute impédance) : le collecteur est ouvert. Le pull-up interne du Deye ramène la broche `TACH` à sa propre tension logique native (**3,3 V, 5 V ou 12 V**). Aucun courant ni aucune tension du Deye ne peut remonter vers le Wemos !
- **GPIO = `HIGH` (3,3 V)** → Transistor NPN **saturé** :
  - Courant de base : \( I_B = \frac{3,3\text{ V} - 0,7\text{ V}}{2,2\text{ k}\Omega} \approx 1,18\text{ mA} \) (très confortable pour une GPIO ESP8266 limitée à 12 mA).
  - Même dans le pire cas où le Deye tirerait au 12 V via un pull-up très fort de `1 kΩ` (\( I_C = 12\text{ mA} \)), le rapport forcé \( I_C / I_B \approx 10 \ll h_{FE} \) garantit une saturation franche (\( V_{CE(\text{sat})} < 0,15\text{ V} \)), vu comme un `0` logique net en 3,3 V, 5 V et 12 V.
- **`R6`, `R8` = 100 kΩ (pull-down de base)** : maintient `Q1`/`Q2` fermement bloqués pendant le reset ou la mise sous tension de l'ESP8266.
- **Aucune résistance de pull-up ne doit être ajoutée sur le collecteur côté Wemos.**

### Choix du transistor NPN parmi votre stock disponible

| Transistor | Recommandation | \( V_{CEO} \) | \( I_{C(\max)} \) | Brochage TO-92 (face plate vers soi, pattes en bas, gauche → droite) |
|---|---|---|---|---|
| **`2N2222`** (PN2222A) | **Recommandé (1er choix)** | 40 V | 600 mA | **E — B — C** *(vérifier : version 2N2222A métal/TO-92 parfois inversée selon fabricant, contrôler au multimètre)* |
| **`2N3904`** | **Excellent** | 40 V | 200 mA | **E — B — C** |
| **`BC547` / `BC548`** | **Excellent** | 45 V / 30 V | 100 mA | **C — B — E** *(inversé par rapport au 2N3904 !)* |
| **`BC337`** | **Excellent** | 45 V | 800 mA | **C — B — E** |
| **`2N5551`** | **Très bon** (haute tension) | 160 V | 600 mA | **E — B — C** |
| **`S8050` / `SS8050` / `S9013` / `S9014`** | Compatible | 25–45 V | 100–500 mA | **E — B — C** |
| **`C1815` / `C945`** | Compatible | 50 V | 150 mA | **E — C — B** *(base à droite !)* |
| ~~`S9018`~~ | **À éviter** (RF HF) | **15 V** | 50 mA | Marge en tension trop faible près de 12–13,5 V |

---

## 6. Schéma détaillé — Bloc 4 : LED d'état

La LED bleue intégrée du Wemos (`D4` / `GPIO2`, active **BAS**) fonctionne immédiatement sans aucun composant supplémentaire. Si le Wemos est enfermé dans un boîtier, une LED externe peut être ajoutée sur `D7` (`GPIO13`) :

```
   WEMOS D7 (GPIO13) ----[ R9: 330 Ω ]---->|----+---- GND
                                         LED1
                                    (Verte / Bleue)
```

| État visuel de la LED | Signification |
|---|---|
| **Allumée fixe (ON continu)** | Simulation TACH active sur les **2 canaux** (9 cm + 6 cm) |
| **Clignotement rapide (250 ms ON / 250 ms OFF)** | Simulation TACH active sur **1 seul canal** (l'autre ventilateur est à l'arrêt) |
| **Pulsation lente (150 ms ON / 1350 ms OFF)** | Système prêt, **en attente de signal** (les 2 ventilateurs sont à l'arrêt) |

---

## 7. Tableau récapitulatif du brochage Wemos D1 Mini V2.3.0

| Broche Wemos | GPIO ESP8266 | Rôle | Justification matérielle |
|---|---|---|---|
| `5V` | — | Alimentation 5,0 V (depuis Buck) | Alimente le LDO interne `RT9013-33GB` (max 5,5 V) |
| `3V3` | — | Référence 3,3 V pour `R1` et `R3` | Pull-up propre des entrées TACH Noctua |
| `GND` | — | Masse commune | Reliée aux GND Deye, Noctua, Buck, émetteurs `Q1`/`Q2` |
| **`D1`** | `GPIO5` | Sortie TACH → Deye 9 cm (`R5` → `Q1`) | Aucune contrainte de boot, aucun glitch au démarrage |
| **`D2`** | `GPIO4` | Sortie TACH → Deye 6 cm (`R7` → `Q2`) | Aucune contrainte de boot, aucun glitch au démarrage |
| **`D5`** | `GPIO14` | Entrée TACH ← Noctua 9 cm | Aucune contrainte de boot, interruption matérielle supportée |
| **`D6`** | `GPIO12` | Entrée TACH ← Noctua 6 cm | Aucune contrainte de boot, interruption matérielle supportée |
| **`D4`** | `GPIO2` | LED intégrée (active BAS) | Sortie LED d'état intégrée (aucun tirage externe au boot) |
| **`D7`** | `GPIO13` | LED externe optionnelle (active HAUT) | Miroir de la LED d'état (via `R9 = 330 Ω`) |

*(Les broches de boot-strap `D3`/`GPIO0` et `D8`/`GPIO15` ainsi que `D0`/`GPIO16` sans interruption sont volontairement laissées inutilisées.)*

---

## 8. Nomenclature complète (BOM)

| Réf. | Quantité | Composant | Valeur / Modèle | Rôle |
|---|---:|---|---|---|
| `U1` | 1 | Microcontrôleur | Wemos D1 Mini V2.3.0 (ESP-12S) | Traitement temps réel + serveur Web WiFi |
| `U2` | 1 | Convertisseur Buck DC-DC | Module **MP1584EN** (ou MINI-360 / LM2596) réglé à **5,0 V** | Abaissement 6–13 V → 5 V à haut rendement |
| `D1`, `D2` | 2 | Diode Schottky | **1N5819** (ou SS14 / SB140, 1 A / 40 V) | OU-logique sans retour entre `+Vfan_9cm` et `+Vfan_6cm` |
| `Q1`, `Q2` | 2 | Transistor NPN | **2N2222** (ou 2N3904 / BC547 / BC337 / 2N5551) | Sorties collecteur ouvert compatibles 3,3 V / 5 V / 12 V |
| `R1`, `R3` | 2 | Résistance 1/4 W | **4,7 kΩ** | Pull-up 3,3 V des entrées TACH Noctua |
| `R2`, `R4` | 2 | Résistance 1/4 W | **1 kΩ** | Protection + filtre passe-bas EMI d'entrée |
| `R5`, `R7` | 2 | Résistance 1/4 W | **2,2 kΩ** | Résistance de base des transistors NPN `Q1`/`Q2` |
| `R6`, `R8` | 2 | Résistance 1/4 W | **100 kΩ** | Pull-down de base (blocage garanti au boot) |
| `C1` | 1 | Condensateur électrolytique | **470 µF / 25 V** | Réservoir d'entrée après les diodes OR-ing |
| `C3` | 1 | Condensateur électrolytique | **470 µF / 10 V** (Low-ESR) | Découplage 5 V (pics TX WiFi ~300 mA) |
| `C2`, `C4` | 2 | Condensateur céramique | **100 nF / 50 V** | Découplage HF entrée et sortie du Buck |
| `C5`, `C6` | 2 | Condensateur céramique *(optionnel)* | **10 nF / 50 V** | Filtrage EMI haute fréquence sur entrées TACH |
| `JP1` | 1 | Cavalier 2 broches *(ou `D3` 1N5819)* | Pas 2,54 mm | Isolation alimentation lors du flash USB |
| `R9`, `LED1` | 1+1 | Résistance + LED *(optionnel)* | **330 Ω** + LED 3 ou 5 mm | Report LED d'état en façade de boîtier |
