# Schema electronique complet — Simulateur tach Deye SUN-8K-SG05LP1-EU-AM2-P

## 1. Vue d'ensemble du systeme

```
+----------------+     +------------------+     +------------------+
|  Connecteur    |     |  Connecteur      |     |  Onduleur Deye   |
|  Ventilateur   |     |  Ventilateur     |     |  SUN-8K-SG05LP1  |
|  12V (+12V)    |     |  12V (+12V)      |     |  (entrees tach)  |
|  GND           |     |  GND             |     |                  |
|  Tach (Noctua) |     |  Tach (Noctua)   |     |                  |
+-------+--------+     +-------+----------+     +--------+---------+
        |                      |                         |
        |                      |                         |
        v                      v                         v
+----------------+     +------------------+     +------------------+
|  Circuit       |     |  Circuit         |     |  Circuit         |
|  d'entree A    |     |  d'entree B      |     |  de sortie       |
|  (Noctua ->    |     |  (Noctua ->      |     |  (ESP8266 ->     |
|   ESP8266)     |     |   ESP8266)       |     |   Deye)          |
+-------+--------+     +-------+----------+     +--------+---------+
        |                      |                         |
        |                      |                         |
        v                      v                         v
+---------------------------------------------------------------+
|                    Wemos D1 Mini (ESP8266)                      |
|                    Alimentation depuis +12V                     |
+---------------------------------------------------------------+
```

## 2. Alimentation

### 2.1 Principe

Le Wemos D1 Mini est alimente depuis les connecteurs ventilateur (+12V). Les deux connecteurs ne sont pas forcément alimentes en même temps ni à la même tension. La solution utilise :

- Un **convertisseur abaisseur DC-DC** (ex: Mini360, LM2596) pour convertir +12V en +5V (ou +3.3V directement vers le pin 3V3 du Wemos).
- Une **diode OR** (deux diodes Schottky, ex: 1N5819) pour combiner les deux sources +12V sans conflit.

### 2.2 Schema d'alimentation

```
Connecteur Vent. A (+12V) ----+----|>|----+
                              |  D1 (1N5819) |
                              |              |
                              +----+---------+----> +12V_BUS ----> DC-DC (Mini360) ----> +5V ----> Wemos D1 Mini (pin 5V)
                              |              |
Connecteur Vent. B (+12V) ----+----|>|----+
                              |  D2 (1N5819) |
                              |              |
GND (commun) -----------------+--------------+----> GND ----> Wemos D1 Mini (pin G)
```

**Composants :**
- D1, D2 : 1N5819 (ou toute diode Schottky 1A, Vf ~0.3V)
- DC-DC : Mini360 (entree 4.5-38V, sortie reglable 0.8-35V) regle sur 5V, ou LM2596.
- Capacite de decouplage : 100uF electrolitique + 100nF ceramique sur le bus +12V_BUS.
- Capacite de sortie DC-DC : 100uF electrolitique + 100nF ceramique sur le +5V.

**Note :** Si le DC-DC est regle sur 3.3V directement, alimenter le pin 3V3 du Wemos (moins efficace, courant limite plus faible). Preferer 5V vers le pin 5V (via regulateur onboard du Wemos).

## 3. Circuits d'entree (Noctua -> ESP8266)

### 3.1 Signal tach Noctua

Les ventilateurs Noctua ont une sortie tach **open-collector** (transistor interne NPN, collecteur en sortie). Le signal est donc une impulsion qui tire la ligne vers GND quand le transistor导通, et la ligne est remontee par une resistance de pull-up interne ou externe.

**Important :** La tension que l'onduleur applique sur sa broche tach est inconnue (3.3V, 5V ou 12V). Le circuit d'entree doit donc fonctionner dans tous les cas.

### 3.2 Schema circuit d'entree (x2, un par canal)

**Solution recommandee : transistor NPN en suiveur/inviteur**

Le tach Noctua est open-collector. Cote onduleur, la ligne tach est probablement remontee par une resistance vers une tension (3.3V, 5V ou 12V). Quand le ventilateur tourne, le transistor interne tire la ligne vers GND a chaque impulsion.

Pour lire ce signal avec l'ESP8266 (GPIO 3.3V max), on utilise un **transistor NPN** qui isole completement le circuit de l'onduleur du GPIO de l'ESP8266 :

```
                    +3.3V (ESP8266)
                      |
                     R3 (10k) pull-up
                      |
Tach Noctua ----+----+----+----> ESP8266 GPIO (entree)
|    |
|   R1 (10k)
|    |
|   Base Q1 (NPN)
|    |
|   Emetteur Q1 ---- GND
|
GND (collecteur interne du Noctua)
```

**Fonctionnement :**
- Quand le tach Noctua est au repos (transistor interne off), la ligne est montee par la resistance pull-up interne de l'onduleur (vers 3.3V/5V/12V). Le transistor Q1 est passe par la tension via R1.
- Quand le tach tire vers GND, Q1 se bloque, le collecteur monte vers +3.3V via R3.
- Donc : tach bas -> GPIO haut, tach haut -> GPIO bas. On inverse la logique, mais comme on compte les fronts, c'est indifferente.

**Composants :**
- Q1 : tout NPN parmi 2N2222, 2N3904, BC547, BC548, S9013, S9014, S8050, SS8050, C1815, C945, 2N5551, BC337, S9018.
- R1 : 10k (limite le courant dans la base, protege contre 12V).
- R3 : 10k (pull-up vers +3.3V cote ESP8266).

**Avantage :** Isolation galvanique complete (le transistor NPN isole le tach de l'onduleur du GPIO de l'ESP8266). Fonctionne quelle que soit la tension du tach (3.3V, 5V, 12V).

**Note :** Si la tension du tach est 12V, le courant dans la base sera de (12V - 0.7V) / 10k = 1.1mA, ce qui est suffisant pour saturer le transistor avec un pull-up de 10k (courant collecteur ~0.33mA). Si la tension est 3.3V, le courant base sera de (3.3V - 0.7V) / 10k = 0.26mA, ce qui est limite mais suffisant pour un pull-up de 10k. Pour plus de marge, on peut reduire R1 a 4.7k.

## 4. Circuits de sortie (ESP8266 -> Deye)

### 4.1 Signal tach vers l'onduleur

L'onduleur lit le signal tach. On doit lui envoyer un signal simule (RPM x ratio). Le signal doit etre compatible avec l'entree tach de l'onduleur (tension inconnue, probablement open-collector cote onduleur aussi).

### 4.2 Schema circuit de sortie (x2, un par canal)

```
ESP8266 GPIO ----+---- R4 (1k) ----+---- Base Q2 (NPN)
                 |                 |
                GND               Emetteur Q2 ---- GND
                                 
Collecteur Q2 ----+----> vers broche tach de l'onduleur
                  |
                 (la broche tach de l'onduleur a deja sa propre pull-up interne)
```

**Fonctionnement :**
- ESP8266 GPIO haut -> Q2导通 -> collecteur bas (tire vers GND) -> simule une impulsion tach.
- ESP8266 GPIO bas -> Q2 bloque -> collecteur monte (pull-up interne de l'onduleur) -> repos.

**Composants :**
- Q2 : meme type que Q1 (NPN quelconque parmi la liste).
- R4 : 1k (limite le courant dans la base).

**Note importante :** La broche tach de l'onduleur est probablement open-collector cote onduleur aussi (le ventilateur d'origine est open-collector). Donc on n'a pas besoin de pull-up externe : l'onduleur fournit deja la pull-up interne. Le transistor Q2 tire simplement la ligne vers GND a chaque impulsion.

## 5. LED indicateur

### 5.1 Schema

```
ESP8266 GPIO2 (D4) ----+---- R6 (330) ----+---- Anode LED
                                          |
                                         Cathode LED ---- GND
```

**Note :** La LED onboard du Wemos D1 Mini est deja sur GPIO2 (D4), active LOW. Donc on peut l'utiliser directement sans composant externe. Si on veut une LED externe, utiliser le schema ci-dessus.

## 6. Liste des composants

| Reference | Composant | Quantite | Notes |
|-----------|-----------|----------|-------|
| D1, D2 | 1N5819 (diode Schottky) | 2 | Diode OR alimentation |
| U1 | Mini360 ou LM2596 | 1 | Convertisseur DC-DC 12V -> 5V |
| C1, C2 | 100uF electrolitique | 2 | Decouplage |
| C3, C4 | 100nF ceramique | 2 | Decouplage haute frequence |
| Q1, Q3 | NPN (2N3904, BC547, etc.) | 2 | Entree tach (isolation) |
| Q2, Q4 | NPN (2N3904, BC547, etc.) | 2 | Sortie tach vers onduleur |
| R1, R4 | 10k / 1k | 3 | Limitation courant base (R1=10k entree, R4=1k sortie) |
| R3 | 10k | 2 | Pull-up entree (cote ESP8266) |
| R6 | 330 | 1 | LED (si externe) |
| LED | LED rouge/verte | 1 | Indicateur (optionnel si LED onboard) |

## 7. Brochage Wemos D1 Mini

| Broche Wemos | GPIO | Fonction |
|--------------|------|----------|
| D1 | GPIO5 | Tach entree canal A (Noctua 9cm) |
| D2 | GPIO4 | Tach entree canal B (Noctua 6cm) |
| D5 | GPIO14 | Tach sortie simulee canal A (vers Deye) |
| D6 | GPIO12 | Tach sortie simulee canal B (vers Deye) |
| D4 | GPIO2 | LED indicateur (onboard, active LOW) |
| 5V | - | Alimentation +5V depuis DC-DC |
| G | - | GND commun |

## 8. Schema complet (tous les circuits)

```
                    +12V_BUS (depuis diode OR)
                          |
                    +-----+-----+
                    |  Mini360  |
                    |  DC-DC    |
                    |  12V->5V  |
                    +-----+-----+
                          |
                         +5V
                          |
                    +-----+-----+
                    |  Wemos    |
                    |  D1 Mini  |
                    +-----+-----+
                          |
         +----------------+----------------+
         |                |                |
         |                |                |
    GPIO5 (D1)        GPIO4 (D2)       GPIO14 (D5)  GPIO12 (D6)
         |                |                |                |
         |                |                |                |
    +----+----+      +----+----+      +----+----+      +----+----+
    | Q1      |      | Q3      |      | Q2      |      | Q4      |
    | NPN     |      | NPN     |      | NPN     |      | NPN     |
    | entree A|      | entree B|      | sortie A|      | sortie B|
    +----+----+      +----+----+      +----+----+      +----+----+
         |                |                |                |
         |                |                |                |
    Tach A (Noctua)  Tach B (Noctua)  Tach A vers Deye  Tach B vers Deye
    (9cm)            (6cm)
```

## 9. Remarques importantes

1. **Isolation :** Les transistors NPN fournissent une isolation galvanique entre le circuit de l'onduleur et l'ESP8266. C'est essencial pour proteger le microcontroleur.

2. **Tension tach inconnue :** Le circuit d'entree avec transistor NPN fonctionne quelle que soit la tension du tach (3.3V, 5V, 12V) car la base du transistor est limitee par R1 et la tension de base-emetteur (~0.7V).

3. **Alimentation double :** La diode OR permet d'alimenter le Wemos depuis l'un ou l'autre connecteur +12V, sans conflit quand les deux sont alimentes.

4. **Stabilite du signal :** Le signal de sortie est genere par le moteur waveform du core ESP8266 (timer1 en NMI), donc tres stable et independant du WiFi.

5. **LED onboard :** La LED du Wemos D1 Mini est sur GPIO2 (D4), active LOW. Pas besoin de composant externe.