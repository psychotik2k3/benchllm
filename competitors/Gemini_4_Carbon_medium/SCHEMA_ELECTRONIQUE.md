# Schéma Électronique Complet & Dossier d'Ingénierie
## Simulateur Tachymétrique Noctua pour Onduleur Deye SUN-8K-SG05LP1-EU-AM2-P

![Schéma électronique complet](./schema_complet.svg)

---

## 1. Synthèse des caractéristiques aérauliques et électriques

| Canal | Ventilateur d'origine (Deye) | Remplacement (doublé en parallèle) | Courant total (12 V) | RPM réels (12 V) | RPM cibles (Deye) | Ratio par défaut |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Canal 1 (9 cm)** | 1× NMB `09225VE-12N-CU` (0,52 A) | **2× Noctua `NF-A9-FLX`** (2 × 0,07 A) | **0,14 A** (< 0,52 A : sûr) | **1 600 RPM** (53,3 Hz) | **4 500 RPM** (150,0 Hz) | **× 2,8125** (`2.81`) |
| **Canal 2 (6 cm)** | 1× NMB `06025VE-12N-CL` (0,22 A) | **2× Noctua `NF-A6x25-FLX`** (2 × 0,12 A) | **0,24 A** (≈ 0,22 A : sûr) | **3 000 RPM** (100,0 Hz) | **7 000 RPM** (233,3 Hz) | **× 2,3333** (`2.33`) |

> **Règle impérative pour les ventilateurs doublés :**
> Sur chaque canal, les deux ventilateurs Noctua ont leurs fils **Noir (`GND`)** et **Jaune (`+12V`)** câblés en parallèle directement sur le connecteur ventilateur correspondant de l'onduleur Deye. En revanche, **seul le fil Vert (`TACH`, broche 3) du ventilateur n°1** de chaque paire est relié à notre circuit d'entrée. Le fil `TACH` du second ventilateur doit rester **isolé (non connecté)** : relier deux sorties collecteur ouvert ensemble provoquerait des battements de phase et un comptage erratique (jusqu'à 4 impulsions/tour).

---

## 2. Respect strict du matériel disponible (Zéro diode, zéro Zener, zéro régulateur externe)

La nomenclature ci-dessous utilise **exclusivement** :
- Le microcontrôleur **Wemos D1 Mini V2.3.0** (`ESP-12S` / régulateur LDO `ME6211C33` intégré + condensateurs céramiques MLCC d'entrée/sortie déjà présents sur la carte + LED bleue intégrée sur `D4`/`GPIO2`),
- Des **résistances** standard 1/4 W,
- Des **transistors NPN** issus exclusivement de la liste fournie (`S8050`, `SS8050`, `BC337`, `BC547`, `2N2222`).

---

## 3. Schéma détaillé bloc par bloc

### Bloc 1 — Alimentation mutualisée double source (`OR-ing`) + Régulateur linéaire série discret (`4,79 V`)

#### Pourquoi ce montage est critique (et les deux pièges physiques évités) :
1. **Piège n°1 — Claquage inverse $V_{EBO}$ si l'on câblait un NPN en diode Base-Émetteur :**
   La jonction Base–Émetteur d'un transistor NPN silicium (`BC547`, `BC337`, `S8050`, `2N2222`) possède une tension de claquage inverse **$V_{EBO}$ de seulement 5 V à 6 V** ! Si un connecteur Deye est à `+12 V` pendant que l'autre est à `0 V` (ou `7 V`), une « diode B-E » entrerait en avalanche Zener et réinjecterait ~6 V dans le connecteur éteint.
   - **Solution retenue :** Utiliser la **jonction PN Base–Collecteur (Anode = Base, Cathode = Collecteur, Émetteur laissé en l'air `NC`)** de transistors `S8050` (courant de base continu admissible $I_B = 200\text{ mA}$, tension inverse **$V_{CBO} = 40\text{ V}$**, courant de fuite inverse $I_{CBO} < 100\text{ nA}$). Deux branches parallèles équilibrées par $4,7\text{ }\Omega$ portent la capacité à **$400\text{ mA}$ continus** par rail avec zéro retour de courant vers un connecteur non alimenté ou sous-alimenté.
2. **Piège n°2 — Surtension sur le LDO `ME6211C33` du Wemos OU échauffement excessif d'un boîtier TO-92 :**
   La broche `5V` du Wemos D1 Mini V2.3.0 attaque l'entrée du LDO `ME6211C33M5G` dont la plage valide est **`3,65 V` min (dropout à 300 mA) à `6,0 V` max recommandé (`6,5 V` max absolu)**. Par ailleurs, en mode **WiFi AP+STA simultané**, le récepteur RF de l'ESP8266 ne dort jamais ($I_{moy} \approx 90\text{ mA}$, pointes TX à $300\text{ mA}$), soit $\sim 0,72\text{ W}$ à dissiper sous $12,5\text{ V}$ — trop pour un unique boîtier TO-92.
   - **Solution retenue :** Un **régulateur linéaire série discret à contre-réaction $V_{BE}$** composé :
     - d'un amplificateur d'erreur **`Q9` (`BC547`)** asservissant la tension de sortie à :
       $$V_{REG} = V_{BE(Q9)} \cdot \left(1 + \frac{R_{10}}{R_{11}}\right) + I_{B(Q9)} R_{10} \approx 0,65 \times \left(1 + \frac{6,2\text{ k}\Omega}{1,0\text{ k}\Omega}\right) + 0,11\text{ V} = \mathbf{4,79\text{ V}}$$
       Sur toute la plage thermique $0\,^\circ\text{C} \to +70\,^\circ\text{C}$, $V_{REG}$ reste confiné entre **$4,11\text{ V}$ et $5,27\text{ V}$** (marge confortable vis-à-vis de `3,65 V` min et `6,0 V` max, contrairement à un claquage inverse $V_{EBO}$ aléatoire entre 6 V et 10 V qui détruirait le Wemos).
     - d'un driver Darlington **`Q5` (`BC337`)** pilotant **3 transistors ballasts en parallèle `Q6`, `Q7`, `Q8` (`3× SS8050`, $1,5\text{ A} / 1\text{ W}$)** équilibrés par des résistances d'émetteur de **$3,3\text{ }\Omega$** (`R6`, `R7`, `R8`). Chaque transistor ne dissipe ainsi que **~215 mW** ($\Delta T < 30\,^\circ\text{C}$) sous $12,5\text{ V}$, tout en maintenant $V_{REG} > 3,8\text{ V}$ lors d'une pointe WiFi de $320\text{ mA}$ même si l'onduleur abaisse la tension ventilateur à $7,0\text{ V}$ !

```text
                       ÉTAGE OR-ING HAUTE TENUE INVERSE (V_CBO = 40 V)
Connecteur Deye 9 cm                                    (Émetteurs E coupés / non connectés !)
+V_9CM (0 ou 7..13,8V) o---+---[ R1 : 4.7 Ω ]--->| (B   C) Q1 (S8050, E=NC) ---+
                           |                                                    |
                           +---[ R2 : 4.7 Ω ]--->| (B   C) Q2 (S8050, E=NC) ---+---+---> Rail V_OR
                                                                               |   |
Connecteur Deye 6 cm                                                           |   |
+V_6CM (0 ou 7..13,8V) o---+---[ R3 : 4.7 Ω ]--->| (B   C) Q3 (S8050, E=NC) ---+   |
                           |                                                       |
                           +---[ R4 : 4.7 Ω ]--->| (B   C) Q4 (S8050, E=NC) -------+


                       RÉGULATEUR LINÉAIRE SÉRIE DISCRET 4,79 V (DARLINGTON + 3x BALLASTS)
Rail V_OR o--------+------------------------+-------------------+-------------------+
                   |                        |                   |                   |
             [ R5 : 1.2 kΩ ]                | (C)               | (C)               | (C)
                   |                    Q5 (BC337)          Q6 (SS8050)         Q7 (SS8050)     Q8 (SS8050)
                   +-------> (B) Q5         | (E)               | (E)               | (E)       (C au V_OR,
                   |                        +---------+---------+---------+---------+            B commune,
                 (C)                        |         |                   |                      E -> R8)
      Q9 (BC547)  /  <--+               [R9:4.7kΩ] [R6:3.3Ω]           [R7:3.3Ω]   [R8:3.3Ω]
      Ampli err.  \     |                   |         |                   |           |
                 (E)    |                   +---------+-------------------+-----------+---+---> Broche 5V Wemos
                   |    |                                                                 |     (V_REG = 4,79 V)
                   |    +-------------------+                                             |
                   |                        |                                             |
                   |                  [ R10 : 6.2 kΩ ]  (ou 5.6 kΩ + 560 Ω en série) [ R12 : 1.0 kΩ ]
                   |                        |                                         (Charge min 4,8 mA)
                   |                        +--- Nœud FB (~0,65 V)                        |
                   |                        |                                             |
                   |                  [ R11 : 1.0 kΩ ]                                    |
                   |                        |                                             |
GND COMMUN o-------+------------------------+---------------------------------------------+---> Broche GND Wemos
```

---

### Bloc 2 — Circuits d'entrée tachymétrique immunisés EMI & protégés 12 V (Noctua $\rightarrow$ ESP8266)

Dans un onduleur hybride de 8 kW, le hachage IGBT/MOSFET génère un fort bruit électromagnétique en mode commun. De plus, une erreur de câblage envoyant `+12 V` sur une broche de l'ESP8266 détruirait instantanément le microcontrôleur.

Chaque canal utilise un étage tampon inverseur NPN saturé (`Q10` et `Q11`, `BC547` ou `2N3904`) :
- **Tirage local raide (`4,7 kΩ` au `3V3`)** : impose un courant de $0,7\text{ mA}$ dans le capteur Hall du Noctua (10× plus immunisé aux parasites que le `INPUT_PULLUP` interne de ~45 kΩ de l'ESP8266, tout en restant très en deçà des 5 mA max du Noctua).
- **Protection 12 V intégrale** : même si l'entrée `TACH_IN` touche accidentellement le `+12 V`, `R14`/`R18` (`10 kΩ`) limite le courant de base à $1,1\text{ mA}$ et l'ESP8266 ne voit jamais plus de `3,30 V`.
- **Détection sur le front actif du capteur Hall** : lorsque le transistor interne du Noctua tire franchement la ligne à `GND` (front descendant ultra-raide), `Q10`/`Q11` se bloque net et présente un front montant `0 V -> 3,3 V` propre sur `D5` (`GPIO14`) / `D6` (`GPIO12`), capturé par la NMI.

```text
CANAL 1 — VENTILATEURS 9 CM (2x Noctua NF-A9-FLX) :
                                    3V3 Wemos                      3V3 Wemos
                                        |                              |
Noctua 9cm #2 : GND + +V_9CM uniquement |                              |
                (Pin 3 TACH isolée !) [R13 : 4.7 kΩ]             [R16 : 4.7 kΩ]
                                        |                              |
Noctua 9cm #1 (Pin 3 TACH) o------------+---[ R14 : 10 kΩ ]---+        +--------------> D5 (GPIO14) Wemos
                                                              |        | (C)
                                                              +--(B) Q10 (BC547)
                                                              |        | (E)
                                                        [R15 : 47 kΩ]  |
                                                              |        |
GND COMMUN o--------------------------------------------------+--------+


CANAL 2 — VENTILATEURS 6 CM (2x Noctua NF-A6x25-FLX) :
                                    3V3 Wemos                      3V3 Wemos
                                        |                              |
Noctua 6cm #2 : GND + +V_6CM uniquement |                              |
                (Pin 3 TACH isolée !) [R17 : 4.7 kΩ]             [R20 : 4.7 kΩ]
                                        |                              |
Noctua 6cm #1 (Pin 3 TACH) o------------+---[ R18 : 10 kΩ ]---+        +--------------> D6 (GPIO12) Wemos
                                                              |        | (C)
                                                              +--(B) Q11 (BC547)
                                                              |        | (E)
                                                        [R19 : 47 kΩ]  |
                                                              |        |
GND COMMUN o--------------------------------------------------+--------+
```

---

### Bloc 3 — Circuits de sortie universels `3,3 V / 5 V / 12 V` (ESP8266 $\rightarrow$ Onduleur Deye)

Les ventilateurs NMB d'origine possèdent une sortie tachymétrique à **collecteur ouvert NPN** ($V_{CE(\max)} = 15\text{ V}$, $V_{CE(\text{sat})} \le 0,5\text{ V}$). L'onduleur Deye possède donc sa propre résistance de tirage (pull-up) interne reliée à sa tension logique interne inconnue ($3,3\text{ V}$, $5\text{ V}$ ou $12\text{ V}$).

En reproduisant exactement une **sortie à collecteur ouvert NPN** avec un `2N2222` (`Q12`, `Q13` — $V_{CEO} = 30\text{ à }40\text{ V}$, $I_C = 800\text{ mA}$) :
- **Compatibilité automatique universelle sans modification** :
  - Si le Deye tire à **3,3 V** : niveau HAUT = `3,30 V` ($I_{CEO} < 50\text{ nA}$), niveau BAS $\le 0,20\text{ V}$.
  - Si le Deye tire à **5,0 V** : niveau HAUT = `5,00 V`, niveau BAS $\le 0,22\text{ V}$.
  - Si le Deye tire à **12,0 V** : niveau HAUT = `12,00 V`, niveau BAS $\le 0,30\text{ V}$.
- **Comportement sûr au démarrage et à l'arrêt** : les broches `D1` (`GPIO5`) et `D2` (`GPIO4`) sont les deux seules broches de l'ESP8266 exemptes de tout glitch d'état HAUT au reset. Maintenues au repos par `R22`/`R25` (`22 kΩ` vers `GND`), elles gardent `Q12`/`Q13` bloqués tant qu'aucun ventilateur ne tourne (l'onduleur Deye détectera donc fidèlement `0 RPM` si un ventilateur Noctua venait réellement à tomber en panne !).
- **Résistances série de protection `R23`/`R26` (`33 Ω`)** : amortissent les réflexions sur le câblage tout en ajoutant moins de $0,15\text{ V}$ à l'état bas sous $5\text{ mA}$.

```text
SORTIE CANAL 1 (9 CM — Cible ~4500 RPM / 150 Hz) :

D1 (GPIO5) Wemos o---[ R21 : 2.2 kΩ ]---+---(B) Q12 (2N2222) (C)---[ R23 : 33 Ω ]---> Broche TACH Deye CN_9CM
                                        |          | (E)                               (3,3V / 5V / 12V auto)
                                  [R22 : 22 kΩ]    |
                                        |          |
GND COMMUN o----------------------------+----------+


SORTIE CANAL 2 (6 CM — Cible ~7000 RPM / 233 Hz) :

D2 (GPIO4) Wemos o---[ R24 : 2.2 kΩ ]---+---(B) Q13 (2N2222) (C)---[ R26 : 33 Ω ]---> Broche TACH Deye CN_6CM
                                        |          | (E)                               (3,3V / 5V / 12V auto)
                                  [R25 : 22 kΩ]    |
                                        |          |
GND COMMUN o----------------------------+----------+
```

---

### Bloc 4 — Signalisation visuelle LED

Le Wemos D1 Mini V2.3.0 intègre déjà une **LED bleue** câblée entre `3V3` (via résistance série intégrée) et la broche **`D4` (`GPIO2`, active à l'état BAS)** — aucun composant externe supplémentaire n'est requis :
- **LED allumée fixe** : le système reçoit des impulsions d'au moins un ventilateur Noctua et **simule activement des RPM** vers l'onduleur Deye.
- **Bref flash témoin toutes les 1,5 s (80 ms ON / 1420 ms OFF)** : le Wemos est sous tension, le WiFi est opérationnel et le système **attend un signal tachymétrique** (`0 RPM`).

---

## 4. Nomenclature complète (BOM)

| Réf. | Qté | Composant / Valeur | Rôle dans le circuit | Remplaçants directs autorisés |
| :--- | :---: | :--- | :--- | :--- |
| `U1` | 1 | **Wemos D1 Mini V2.3.0** | Microcontrôleur ESP8266 + LDO 3,3 V + LED statut (`D4`) | — |
| `Q1–Q4` | 4 | **NPN `S8050`** *(Émetteur coupé/NC !)* | Jonctions B-C d'aiguillage `OR` double alimentation ($V_{CBO}=40\text{ V}$) | `SS8050`, `BC337` ($V_{CBO}=50\text{ V}$) |
| `Q5` | 1 | **NPN `BC337`** | Driver Darlington du régulateur linéaire | `S8050`, `SS8050`, `2N2222` |
| `Q6–Q8` | 3 | **NPN `SS8050`** | Transistors ballasts de puissance en parallèle ($3 \times 1\text{ W}$) | `BC337`, `S8050` |
| `Q9` | 1 | **NPN `BC547`** | Amplificateur d'erreur de régulation ($V_{BE} \approx 0,65\text{ V}$) | `BC548`, `2N3904`, `S9014`, `C1815` |
| `Q10, Q11` | 2 | **NPN `BC547`** | Tampons d'entrée tachymétriques (Noctua $\rightarrow$ `D5`, `D6`) | `BC548`, `2N3904`, `C1815`, `C945` |
| `Q12, Q13` | 2 | **NPN `2N2222`** | Sorties collecteur ouvert universelles (`D1`, `D2` $\rightarrow$ Deye) | `BC337`, `BC547`, `2N3904` |
| `R1–R4` | 4 | **4,7 Ω** (1/4 W) | Équilibrage des jonctions `OR` et limitation d'appel | 3,3 Ω à 6,8 Ω |
| `R5` | 1 | **1,2 kΩ** (1/4 W) | Polarisation du driver Darlington `Q5` | 1,0 kΩ à 1,5 kΩ |
| `R6–R8` | 3 | **3,3 Ω** (1/4 W) | Équilibrage thermique des émetteurs `Q6–Q8` + amortissement HF | 2,2 Ω à 4,7 Ω |
| `R9` | 1 | **4,7 kΩ** (1/4 W) | Décharge base-émetteur de `Q6–Q8` sur délestage | 3,3 kΩ à 10 kΩ |
| `R10` | 1 | **6,2 kΩ** (1/4 W) | Pont de contre-réaction haut ($V_{REG} \approx 4,79\text{ V}$) | `5,6 kΩ + 560 Ω` en série |
| `R11, R12` | 2 | **1,0 kΩ** (1/4 W) | Pont de contre-réaction bas (`R11`) + charge minimale (`R12`) | — |
| `R13, R16, R17, R20` | 4 | **4,7 kΩ** (1/4 W) | Pull-ups d'entrées Noctua et collecteurs `Q10`/`Q11` au `3V3` | 3,3 kΩ à 6,8 kΩ |
| `R14, R18` | 2 | **10 kΩ** (1/4 W) | Limitation courant de base `Q10`/`Q11` (protection 12 V) | — |
| `R15, R19` | 2 | **47 kΩ** (1/4 W) | Rappel base-émetteur `Q10`/`Q11` (immunité bruit) | 33 kΩ à 100 kΩ |
| `R21, R24` | 2 | **2,2 kΩ** (1/4 W) | Commande de base des collecteurs ouverts `Q12`/`Q13` (~1,15 mA) | 1,8 kΩ à 3,3 kΩ |
| `R22, R25` | 2 | **22 kΩ** (1/4 W) | Maintien au blocage de `Q12`/`Q13` au reset ESP8266 | 10 kΩ à 47 kΩ |
| `R23, R26` | 2 | **33 Ω** (1/4 W) | Amortissement série sur sorties collecteur ouvert vers Deye | 22 Ω à 47 Ω |

---

## 5. Guide de brochage TO-92 & Protocole de vérification avant mise sous tension

### Attention aux 3 familles de brochage TO-92 (face plate vers vous, pattes vers le bas `1 - 2 - 3`) :
- **`S8050` / `SS8050` / `2N3904` / `PN2222A` / `2N5551`** : **`1 = Émetteur (E)`**, **`2 = Base (B)`**, **`3 = Collecteur (C)`**
  *(Attention : la variante spécifique `P2N2222A` de chez ON Semi inverse le brochage en `1=C, 2=B, 3=E` !)*
- **`BC547` / `BC548` / `BC337`** : **`1 = Collecteur (C)`**, **`2 = Base (B)`**, **`3 = Émetteur (E)`**
- *(Si remplacement par `C1815` / `C945`)* : **`1 = Émetteur (E)`**, **`2 = Collecteur (C)`**, **`3 = Base (B)`**

> **Astuce multimètre en 10 secondes (mode Diode) :**
> Trouvez la patte qui conduit (pointe rouge dessus) vers les deux autres pattes (~`0,65 V`) : c'est la **Base (B)**. Entre les deux autres pattes, celle qui affiche quelques millivolts **de moins** est toujours le **Collecteur (C)**, et celle qui affiche `5 à 15 mV` **de plus** est toujours l'**Émetteur (E)** (plus fortement dopé).

### Checklist de mise en service sécurisée :
1. **Continuité des masses côté onduleur (hors tension)** : vérifier à l'ohmmètre que les broches `GND` des deux connecteurs ventilateurs Deye (`CN_9CM` et `CN_6CM`) sont bien reliées à la même masse commune (`< 0,5 Ω`). *(C'est le cas sur les régulations 3 fils à lecture tachymétrique ; ne jamais relier deux masses si l'onduleur hachait le côté bas).*
2. **Flashage initial par USB** : flasher `deye_fan.ino` sur le Wemos D1 Mini **avant** de le raccorder à l'onduleur (carte sélectionnée dans Arduino IDE : `LOLIN(WEMOS) D1 R2 & mini`).
3. **Validation à blanc de l'alimentation régulée** : avant de souder la broche `5V` du Wemos, appliquer `12 V` sur `+V_9CM` seul, puis sur `+V_6CM` seul : vérifier au voltmètre que `V_REG` vaut bien **`4,6 V à 5,0 V`** et que l'autre entrée reste à **`0,00 V`** (zéro retour).
4. **Connexion WiFi** :
   - Dès la mise sous tension, rejoindre le point d'accès **`Deye-Fan-Sim`** (mot de passe par défaut : **`deye12345`**) puis ouvrir **`http://192.168.4.1`**.
   - Configurer le réseau WiFi domestique (STA) si souhaité et affiner les ratios en temps réel jusqu'à correspondre exactement aux vitesses attendues par l'onduleur.
