# Schéma électronique complet — Adaptateur Tachymètre Noctua pour Deye SUN-8K

Ce document détaille l'ensemble du câblage, des schémas électroniques, du choix des composants et des vérifications de mise en service pour le remplacement des ventilateurs NMB d'un onduleur **Deye SUN-8K-SG05LP1-EU-AM2-P** par des ventilateurs **Noctua NF-A9-FLX** (×2) et **Noctua NF-A6x25-FLX** (×2) pilotés via un **Wemos D1 Mini V2.3.0**.

---

## 1. Vue d'ensemble et choix des ventilateurs

| Canal | Ventilateur d'origine (NMB) | Remplacement (Noctua) | Ratio par défaut | Broches Wemos D1 Mini |
|---|---|---|---|---|
| **Canal 1 (9 cm)** | NMB 09225VE-12N-CU (~5600 RPM, ~0,72 A) | 2 × Noctua NF-A9-FLX (1600 RPM, 2 × 0,11 A = 0,22 A) | **3,50** | Entrée `D5` (GPIO14) / Sortie `D1` (GPIO5) |
| **Canal 2 (6 cm)** | NMB 06025VE-12N-CL (~7000 RPM, ~0,22–0,50 A) | 2 × Noctua NF-A6x25-FLX (3000 RPM, 2 × 0,12 A = 0,24 A) | **2,33** | Entrée `D6` (GPIO12) / Sortie `D2` (GPIO4) |
| **LED d'état** | — | LED bleue intégrée + LED externe optionnelle | — | `D4` (GPIO2, actif BAS) / `D7` (GPIO13, actif HAUT) |

> **Important (doublement des ventilateurs) :** sur chaque canal, les deux Noctua sont alimentés **en parallèle** (`+12V` et `GND`) depuis leur connecteur Deye respectif, mais **seul le fil tach (jaune) d'un seul ventilateur** est raccordé à l'entrée du Wemos. Le fil tach du second ventilateur reste **isolé (non connecté)** afin d'éviter toute collision d'impulsions.

---

## 2. Circuit d'alimentation (OU à diodes + convertisseur Buck 5 V)

### Problématique
Les deux connecteurs ventilateur du Deye (`FAN1` 9 cm et `FAN2` 6 cm) peuvent :
- ne pas être alimentés en même temps ;
- recevoir des tensions différentes (variation de vitesse par tension entre ~6,5 V et 12 V selon la température).

De plus, le régulateur linéaire intégré du Wemos D1 Mini (ME6211) **ne supporte pas plus de 6 V** sur sa broche `5V`.

### Solution
Un **OU câblé par diodes Schottky** (`D1`, `D2`) suivi d'un **module abaisseur DC-DC (Buck) réglé à 5,0 V** :
- Le bus intermédiaire `V_BUS` prend automatiquement la **tension la plus élevée** des deux connecteurs (`max(V_FAN1, V_FAN2) - 0,3 V`).
- Les diodes empêchent tout **retour de courant** d'un connecteur vers l'autre : chaque paire de ventilateurs Noctua reste indépendamment régulée par l'onduleur.
- Le convertisseur Buck (ex. **MP1584EN**, **Mini360** ou **LM2596** réglé à 5,0 V) délivre un 5 V stable même si la tension ventilateur descend vers 6,5–7 V, avec un rendement ~85–90 % (quasi aucun échauffement) et un courant prélevé réduit (~40–60 mA sur le 12 V).

```text
  Connecteur Deye FAN1 (9 cm)
  ┌──────────────────────────┐
  │ +12V_1 ──┬───────────────┼──► +12V Noctua 9cm #1 & #2
  │          │     D1        │
  │          └───►|───┐      │    D1, D2 : Schottky 1N5819 / SS14 (40V, 1A)
  │                   │      │             (à défaut : 1N4007)
  │ GND_1  ──┬────────┼──────┼──► GND Noctua 9cm #1 & #2
  └──────────┼────────┼──────┘
             │        │
  Connecteur Deye FAN2 (6 cm)
  ┌──────────┼────────┼──────┐
  │ +12V_2 ──┼──┬─────┼──────┼──► +12V Noctua 6cm #1 & #2
  │          │  │  D2 │      │
  │          │  └─►|──┴──┬───┴──► V_BUS (6.5V .. 13.5V)
  │          │           │             │
  │ GND_2  ──┴───┬───────┼─────────────┼──────────────┐
  └──────────────┼───────┘             │              │
                 │                 ┌───┴───┐          │
                 │            C_IN │100 µF │          │
                 │            25V  │  ===  │          │
                 │                 └───┬───┘          │
                 │                     │              ▼
                 ├─────────────────────┴───────► IN-  ┌─────────────────┐
                 │                                    │  Convertisseur  │
                 │                       V_BUS ► IN+  │  DC-DC Buck 5V  │
                 │                                    │ (ex. MP1584EN)  │
                 │                                    └────────┬────────┘
                 │                                        OUT+ │  OUT-
                 │                                             │   │
                 │                                        +5V  │   │
                 │                    ┌────────────────────────┤   │
                 │                    │         │              │   │
                 │                ┌───┴───┐ ┌───┴───┐          ▼   │
                 │          C_OUT │470 µF │ │100 nF │   Wemos D1 Mini
                 │           10V  │  ===  │ │  ===  │  ┌──────────────┐
                 │                └───┬───┘ └───┬───┘  │ 5V       3V3 ├──► Rail +3.3V (pull-ups)
                 │                    │         │      │              │
                 └────────────────────┴─────────┴──────┤ GND          │
                                                       └──────────────┘
```

> **Précaution USB :** débrancher le `+5V` issu du Buck (ou couper l'alimentation des ventilateurs) avant de connecter le Wemos D1 Mini en USB à un PC pour le flashage.

---

## 3. Circuits d'entrée : Tach Noctua → ESP8266 (2 canaux identiques)

La sortie tach des ventilateurs Noctua est un **collecteur ouvert** (ou drain ouvert) qui tire le fil jaune vers `GND` deux fois par tour. Elle ne génère aucune tension par elle-même.

Chaque entrée utilise :
- **R_PU = 4,7 kΩ** vers le `3V3` du Wemos : pull-up franche et immunisée au bruit EMI (bien plus robuste que le pull-up interne ~50 kΩ de l'ESP8266).
- **R_S = 1 kΩ** en série : protège la broche GPIO contre les surintensités et transitoires.
- **C_F = 1 nF** (céramique, recommandé / optionnel) : filtre passe-bas RC (\(f_c \approx 34\text{ kHz}\)) éliminant les parasites haute fréquence issus de l'étage de puissance de l'onduleur 8 kW, tout en conservant des fronts nets jusqu'à plusieurs kHz.

```text
  ================ CANAL 1 (9 cm — Noctua NF-A9-FLX #1) ================

                                  +3.3V (Wemos 3V3)
                                         │
                                      [ R1 ] 4.7 kΩ
                                         │
  Noctua 9cm #1 TACH (Jaune) ────────────┼────[ R2: 1 kΩ ]────┬──► Wemos D5 (GPIO14)
                                                              │
                                                          [ C1: 1 nF ] (optionnel)
                                                              │
                                                             GND

  (Noctua 9cm #2 TACH : laissé NON CONNECTÉ / isolé)


  ================ CANAL 2 (6 cm — Noctua NF-A6x25-FLX #1) =============

                                  +3.3V (Wemos 3V3)
                                         │
                                      [ R3 ] 4.7 kΩ
                                         │
  Noctua 6cm #1 TACH (Jaune) ────────────┼────[ R4: 1 kΩ ]────┬──► Wemos D6 (GPIO12)
                                                              │
                                                          [ C2: 1 nF ] (optionnel)
                                                              │
                                                             GND

  (Noctua 6cm #2 TACH : laissé NON CONNECTÉ / isolé)
```

---

## 4. Circuits de sortie : ESP8266 → Tach Deye (universel 3,3 V / 5 V / 12 V)

### Principe
L'onduleur Deye possède sa propre résistance de pull-up interne sur ses entrées tach, raccordée à une tension inconnue (`3,3 V`, `5 V` ou `12 V`). Les ventilateurs NMB d'origine possèdent eux-mêmes une sortie **collecteur ouvert** (\(V_{CE\max} = 15\text{ V}\), \(I_{C\max} = 5\text{ mA}\)).

En utilisant un transistor NPN en **collecteur ouvert** (émetteur à la masse, collecteur directement sur la broche tach de l'onduleur, **sans aucune résistance de pull-up côté ESP8266**) :
- **GPIO = HAUT (3,3 V)** → le transistor NPN est **saturé** → il tire la broche tach du Deye à ~0,15 V (état BAS).
- **GPIO = BAS (0 V)** → le transistor NPN est **bloqué** (haute impédance) → la pull-up interne du Deye ramène la broche à sa propre tension (`3,3 V`, `5 V` ou `12 V`).
- L'ESP8266 n'est **jamais** exposé à la tension du Deye : le montage fonctionne sans aucune modification pour 3,3 V, 5 V, 12 V (et jusqu'à 40 V).

### Choix du transistor NPN (dans le stock disponible)
- **Recommandés en priorité :** `2N3904`, `BC547`, `BC548`, `2N2222`, `BC337` (tous \(V_{CEO} \ge 40\text{ V}\), \(h_{FE} \ge 100\), commutation rapide).
- **Également compatibles :** `C1815`, `C945`, `S9013`, `S9014`, `S8050`, `SS8050`, `2N5551`.
- **À éviter :** `S9018` (transistor RF UHF à faible \(V_{CEO} = 15\text{ V}\)).

> **Attention au brochage :** vérifier le brochage E-B-C de votre référence exacte !
> - `2N3904` / `2N2222` (TO-92, face plate vers soi) : **E - B - C** (de gauche à droite)
> - `BC547` / `BC548` / `BC337` (TO-92, face plate vers soi) : **C - B - E** (de gauche à droite)
> - `C1815` / `C945` (TO-92, face plate vers soi) : **E - C - B** (de gauche à droite)

### Dimensionnement des résistances de base
- **R_B = 2,2 kΩ** : courant de base \(I_B = \frac{3,3\text{ V} - 0,7\text{ V}}{2200\ \Omega} \approx 1,18\text{ mA}\). Garantit une saturation franche (\(V_{CE(\text{sat})} < 0,2\text{ V}\)) même si le Deye utilisait une pull-up forte de 1 kΩ sous 12 V (\(I_C = 12\text{ mA}\)), tout en restant largement sous la limite GPIO de l'ESP8266 (12 mA max).
- **R_PD = 100 kΩ** (base vers masse) : maintient le transistor proprement bloqué pendant la phase de démarrage/reset de l'ESP8266 (GPIOs en haute impédance).

```text
  ================ SORTIE CANAL 1 (9 cm → Deye FAN1 TACH) ================

                                        Deye FAN1 TACH (3.3V / 5V / 12V)
                                                      ▲
                                                      │ (aucun pull-up externe !)
                                                    C │
  Wemos D1 (GPIO5) ────[ R5: 2.2 kΩ ]────┬─────── B |/  Q1 (2N3904 / BC547 / 2N2222)
                                         │          |\
                                  [ R6: 100 kΩ ]    E │►
                                         │            │
                                        GND          GND


  ================ SORTIE CANAL 2 (6 cm → Deye FAN2 TACH) ================

                                        Deye FAN2 TACH (3.3V / 5V / 12V)
                                                      ▲
                                                      │ (aucun pull-up externe !)
                                                    C │
  Wemos D2 (GPIO4) ────[ R7: 2.2 kΩ ]────┬─────── B |/  Q2 (2N3904 / BC547 / 2N2222)
                                         │          |\
                                  [ R8: 100 kΩ ]    E │►
                                         │            │
                                        GND          GND
```

---

## 5. LED d'état visuelle

- **LED intégrée du Wemos D1 Mini (`D4` / GPIO2, actif BAS)** : utilisée automatiquement sans câblage supplémentaire.
- **LED externe optionnelle (si le Wemos est dans un boîtier fermé)** :

```text
  Wemos D7 (GPIO13) ────[ R9: 330 Ω ]────►|──── GND
                                       LED (verte ou bleue)
```

| Comportement de la LED | Signification |
|---|---|
| **Allumée fixe** | Simulation RPM active sur les **2 canaux** (9 cm + 6 cm) |
| **Clignotement rapide** (200 ms ON / 200 ms OFF) | Simulation RPM active sur **1 seul canal** |
| **Clignotement lent** (100 ms ON / 1900 ms OFF) | Système prêt, **en attente** d'un signal tach |

---

## 6. Nomenclature complète (BOM)

| Réf. | Quantité | Composant | Rôle |
|---|---:|---|---|
| U1 | 1 | Wemos D1 Mini V2.3.0 (ESP8266) | Microcontrôleur + WiFi + Timer1 NMI |
| U2 | 1 | Module Buck DC-DC réglé à 5,0 V (MP1584EN / Mini360 / LM2596) | Alimentation 5 V depuis 6,5–13,5 V |
| D1, D2 | 2 | Diode Schottky 1N5819 ou SS14 (40 V, 1 A) — ou 1N4007 | OU câblé anti-retour entre FAN1 et FAN2 |
| Q1, Q2 | 2 | Transistor NPN : **2N3904**, **BC547** ou **2N2222** | Sorties tach collecteur ouvert (3,3 V / 5 V / 12 V) |
| R1, R3 | 2 | Résistance 4,7 kΩ (1/4 W) | Pull-up 3,3 V des entrées tach Noctua |
| R2, R4 | 2 | Résistance 1 kΩ (1/4 W) | Protection série des entrées GPIO |
| R5, R7 | 2 | Résistance 2,2 kΩ (1/4 W) | Résistance de base des transistors NPN |
| R6, R8 | 2 | Résistance 100 kΩ (1/4 W) | Pull-down de base (sécurité au boot) |
| C_IN | 1 | Condensateur électrolytique 100 µF / 25 V | Filtrage / maintien du bus `V_BUS` |
| C_OUT | 1 | Condensateur électrolytique 470 µF / 10 V + 100 nF céramique | Découplage des pics de courant WiFi (5 V) |
| C1, C2 | 2 | Condensateur céramique 1 nF (optionnel, recommandé) | Filtrage EMI des entrées tach |
| R9, LED | 1 | Résistance 330 Ω + LED 3 mm/5 mm (optionnel) | Report de la LED d'état hors boîtier |

---

## 7. Vérifications indispensables avant mise sous tension

1. **Régler le module Buck à 5,0 V à vide** (au multimètre) *avant* de le souder au Wemos D1 Mini.
2. **Vérifier la masse commune sur le Deye** (onduleur hors tension, multimètre en mode continuité/ohmmètre) :
   - Confirmer que `GND` du connecteur `FAN1` et `GND` du connecteur `FAN2` sont reliés ensemble (~0 Ω).
   - Confirmer que la régulation de vitesse du Deye se fait bien par le `+12V` (high-side) et que `GND` reste au potentiel de masse châssis/logique. *(C'est le cas standard pour les ventilateurs 3 broches à signal tach, qui nécessitent une masse de référence fixe.)*
3. **Vérifier le brochage E-B-C** des transistors choisis avant soudure.
4. **Première connexion WiFi** : se connecter au point d'accès **`DeyeFan-Config`** (mot de passe **`deyefan1234`**), puis ouvrir **`http://192.168.4.1`** pour ajuster les ratios et renseigner votre WiFi local (STA).
