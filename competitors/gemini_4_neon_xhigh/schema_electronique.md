# Schéma électronique complet — Multiplicateur Tachymétrique Deye SUN-8K-SG05LP1-EU-AM2-P

> Un schéma vectoriel haute résolution est également fourni dans [`schema_electronique.svg`](schema_electronique.svg).

![Schéma électronique complet](schema_electronique.svg)

---

## 1. Bilan des ventilateurs et ratios par défaut

| Canal | Ventilateur d'origine (Deye) | Remplacement (×2 en parallèle) | RPM origine | RPM Noctua | Ratio défaut (`RPM_orig / RPM_Noctua`) | Courant origine | Courant 2× Noctua | Marge disponible |
|---|---|---|---|---|---|---|---|---|
| **Canal 1 (9 cm)** | 1× NMB `09225VE-12N-CU` | 2× Noctua `NF-A9-FLX` | 4 500 RPM | 1 600 RPM | **2,81** | 520 mA | 140 mA (2 × 70 mA) | **+380 mA** |
| **Canal 2 (6 cm)** | 1× NMB `06025VE-12N-CL` | 2× Noctua `NF-A6x25-FLX` | 7 000 RPM | 3 000 RPM | **2,33** | 220 mA | 160 mA (2 × 80 mA) | **+60 mA** |

> **Point clé sur le doublement des ventilateurs :**  
> Les deux ventilateurs Noctua d'un même canal sont alimentés **en parallèle** sur le connecteur `+12V` / `GND` correspondant, mais **un seul fil jaune `TACH` par paire** est relié au Wemos. Le fil `TACH` du second ventilateur doit impérativement rester **non connecté et isolé** (relier deux collecteurs ouverts désynchronisés en parallèle corromprait les impulsions).

---

## 2. Schéma d'alimentation — OR-ing à diodes Schottky + Buck DC-DC 5,0 V

### Contrainte traitée
Les deux connecteurs ventilateur du Deye (`FAN1_V+` = 9 cm et `FAN2_V+` = 6 cm) peuvent être alimentés indépendamment, à des tensions différentes (ex. 0 V, 7 V ou 12 V selon la régulation thermique de l'onduleur).  
De plus, le régulateur LDO interne du Wemos D1 Mini V2.3.0 (**MicrOne ME6211**) supporte au maximum **6,0 V** (6,5 V abs. max) sur sa broche `5V` : il ne faut **jamais** y appliquer 12 V directement.

### Pourquoi un convertisseur Buck DC-DC (et non un régulateur linéaire 7805) ?
- Un ESP8266 en WiFi AP+STA consomme ~100 mA en moyenne avec des pics RF jusqu'à **400 mA**.
- **Avec un Buck DC-DC 5 V (rendement ≈ 85 %)** : le courant tiré sur le rail 12 V n'est que d'environ **50 mA** en moyenne ($\frac{5\text{ V} \times 0,10\text{ A}}{12\text{ V} \times 0,85} \approx 49\text{ mA}$). Même si **seul** le connecteur 6 cm est actif (dimensionné pour 220 mA d'origine), le total reste $160\text{ mA} + 50\text{ mA} = 210\text{ mA} \le 220\text{ mA}$ !
- **Avec un 7805 linéaire**, la consommation directe de 100 à 400 mA sur le 12 V dépasserait la capacité du port 6 cm (220 mA), dissiperait > 1 W en chaleur dans l'onduleur, et décrocherait dès que la tension ventilateur descend sous 7,5 V.

### Schéma ASCII — Bloc Alimentation

```text
  DEYE Connecteur 9 cm                         DEYE Connecteur 6 cm
  (Origine NMB 09225VE)                        (Origine NMB 06025VE)
         |                                              |
   FAN1_V+ (+12V)                                 FAN2_V+ (+12V)
         |                                              |
         +---> [+12V des 2× NF-A9-FLX]                  +---> [+12V des 2× NF-A6x25-FLX]
         |                                              |
         |    D1 : 1N5819 (Schottky)                    |    D2 : 1N5819 (Schottky)
         +-------|>|-------+                            |
                           |                            |
                           +-------------+<|------------+
                           |            (cathodes communes)
                           |
                       [ V_BUS ]  (toujours = max(FAN1_V+, FAN2_V+) - 0,35 V, zéro retour)
                           |
             +-------------+-------------+
             |             |             |
          + === C1        === C2    +---------+
            === 470 µF    === 100nF |  BUCK   |  MP1584EN / Mini-360 / LM2596
             |  25 V       |        |  DC-DC  |  Entrée 5,5–28 V → Sortie réglée à 5,00 V
             |             |        |  IN+    |
             |             |        |   OUT+ -+-----+----|>|----+--------+--------+---> WEMOS 5V
             |             |        |   GND   |     |  D3 1N5819|        |        |     (→ ME6211 3,3V)
             |             |        +----+----+     |   (opt.*) |     + === C3   === C4
             |             |             |          |           |       ===470µF ===100nF
             +-------------+-------------+----------+           |        | 10-16V |
                           |                                    |        |        |
  =========================┴====================================┴========┴========┴===  GND COMMUN
  (FAN1_GND + FAN2_GND + GND 4× Noctua + GND Buck + GND Wemos + Émetteurs Q1/Q2)
```

> `*` **Note sur `D3` (1N5819 optionnelle)** :  
> - Si vous ne branchez jamais l'USB du Wemos pendant que l'onduleur alimente le montage, reliez directement `BUCK OUT+` (réglé à **5,00 V**) à la broche `5V` du Wemos (sans `D3`).  
> - Si vous souhaitez pouvoir brancher le câble USB pour déboguer pendant que le système tourne, insérez `D3` (`1N5819`, anode côté Buck, cathode côté Wemos `5V`) et réglez le Buck à **5,30 V** (après la chute de ~0,35 V, le Wemos reçoit ~4,95 V et le Buck est protégé contre tout retour 5 V depuis l'USB).

---

## 3. Schéma des circuits d'entrée (Noctua → ESP8266)

### Fonctionnement
Les ventilateurs Noctua 3 broches ont une sortie tachymétrique **collecteur ouvert** (2 impulsions par tour, rapport cyclique 50 %) qui met le fil jaune à la masse deux fois par révolution et le laisse flottant entre-temps.
- **`R_PU = 4,7 kΩ`** vers le **`3V3`** du Wemos impose un niveau haut propre de 3,3 V avec une forte immunité au bruit EMI (courant absorbé par le Noctua : $3,3\text{ V} / 4,7\text{ k}\Omega = 0,70\text{ mA} \ll 5\text{ mA}$ max).
- **`R_SER = 1 kΩ`** protège la broche GPIO de l'ESP8266 contre tout courant de défaut ou décharge électrostatique.
- **`C_F = 10 nF`** *(optionnel mais recommandé dans un onduleur 8 kW)* forme avec `R_PU`/`R_SER` un filtre passe-bas RC matériel ($f_c \approx 2,8\text{ kHz}$) qui élimine les parasites HF des IGBT avant l'ESP8266, sans affecter le signal tach (10–150 Hz). Le firmware applique en plus un filtre numérique anti-parasites de 300 µs dans la NMI.

### Schéma ASCII — Entrées Canal 1 (9 cm) & Canal 2 (6 cm)

```text
                                 WEMOS 3V3 (+3,3 V)
                                         |
                           +-------------+-------------+
                           |                           |
                        [ R_PU1 ]                   [ R_PU2 ]
                        [ 4,7 kΩ ]                  [ 4,7 kΩ ]
                           |                           |
  Noctua NF-A9 #1          |       R_SER1              |
  Fil JAUNE (TACH) --------+------[ 1 kΩ ]----+-------> D5 (GPIO14)  [Canal 1 : 9 cm]
  (NF-A9 #2 TACH = NC)                        |
                                           === C_F1 (10 nF, opt.)
                                              |
                                             GND

  Noctua NF-A6x25 #1               R_SER2
  Fil JAUNE (TACH) --------+------[ 1 kΩ ]----+-------> D6 (GPIO12)  [Canal 2 : 6 cm]
  (NF-A6x25 #2 TACH = NC)                     |
                                           === C_F2 (10 nF, opt.)
                                              |
                                             GND
```

> **Code couleur standard Noctua 3 broches :** Noir = `GND`, Rouge = `+12V`, Jaune = `TACH`.  
> *(Vérifier toujours la correspondance des broches sur le connecteur de l'onduleur Deye avant de sertir/souder !)*

---

## 4. Schéma des circuits de sortie (ESP8266 → Deye, universel 3,3 V / 5 V / 12 V)

### Contrainte traitée
La tension de pull-up appliquée par le Deye sur ses entrées tach est inconnue (**3,3 V**, **5 V** ou **12 V**).  
La solution doit émuler exactement un ventilateur réel (sortie **collecteur ouvert**), sans jamais injecter de tension vers l'onduleur ni exposer l'ESP8266 (3,3 V) à une tension supérieure.

### Dimensionnement électrique (valable de 3,3 V à 12 V sans modification)
- **Transistor NPN en émetteur commun (`Q1`, `Q2` : `2N3904`)** :
  - Tenue en tension : $V_{CEO} = 40\text{ V} \gg 12\text{ V}$ (marge > 3×).
  - À l'état bloqué (`GPIO = LOW` ou Wemos éteint/en boot) : le collecteur est en haute impédance ($I_{CEO} < 50\text{ nA}$). La pull-up interne du Deye impose sa propre tension nominale (3,3 V, 5 V ou 12 V). **Aucune résistance de pull-up ne doit être ajoutée côté Wemos.**
  - À l'état saturé (`GPIO = HIGH = 3,3 V`) :
    $$I_B = \frac{3,3\text{ V} - 0,7\text{ V}}{1\text{ k}\Omega} - \frac{0,7\text{ V}}{47\text{ k}\Omega} \approx 2,58\text{ mA}$$
    - Courant tiré sur le GPIO ESP8266 : **2,6 mA** (très inférieur au max de 12 mA).
    - Avec un gain forcé conservateur $\beta_{\text{sat}} = 10$, le transistor sature franchement ($V_{CE(\text{sat})} < 0,15\text{ V}$) jusqu'à **$I_C = 26\text{ mA}$** — ce qui couvre aussi bien une pull-up classique de 10 kΩ à 3,3 V ($0,33\text{ mA}$) qu'une pull-up forte de 1 kΩ ou un optocoupleur sous 12 V ($12\text{ mA}$) !
- **`R_PD = 47 kΩ`** entre Base et `GND` : maintient le transistor fermement bloqué pendant le reset de l'ESP8266 et accélère le blocage.

### Schéma ASCII — Sorties Canal 1 (9 cm) & Canal 2 (6 cm)

```text
  CANAL 1 (9 cm) :                                                DEYE Entrée TACH 9 cm
                                                                  (pull-up interne 3,3V/5V/12V)
                                                                           ^
                                                                           | (Collecteur ouvert :
                                                                         C |  aucune pull-up ici !)
                              R_B1                                    +----+
  WEMOS D1 (GPIO5) ---------[ 1 kΩ ]--------+-----------------------B | Q1   2N3904 (NPN)
                                            |                         +----+
                                         [ R_PD1 ]                       E |
                                         [ 47 kΩ ]                         |
                                            |                              |
                                           GND                            GND


  CANAL 2 (6 cm) :                                                DEYE Entrée TACH 6 cm
                                                                  (pull-up interne 3,3V/5V/12V)
                                                                           ^
                                                                           | (Collecteur ouvert :
                                                                         C |  aucune pull-up ici !)
                              R_B2                                    +----+
  WEMOS D2 (GPIO4) ---------[ 1 kΩ ]--------+-----------------------B | Q2   2N3904 (NPN)
                                            |                         +----+
                                         [ R_PD2 ]                       E |
                                         [ 47 kΩ ]                         |
                                            |                              |
                                           GND                            GND
```

### Compatibilité des transistors NPN disponibles (et brochage vu face plate !)

> **ATTENTION AU BROCHAGE !** Tous les boîtiers TO-92 n'ont **pas** le même ordre de pattes (face plate tournée vers vous, pattes vers le bas, de gauche à droite) :

| Transistor (stock dispo) | Recommandé ? | $V_{CEO}$ | $I_{C\max}$ | Brochage TO-92 (face plate vers soi) | Remarque |
|---|---|---|---|---|---|
| **`2N3904`** | **Idéal (1er choix)** | 40 V | 200 mA | **E - B - C** | Commutation rapide, très faible fuite |
| **`BC547` / `BC548`** | **Excellent** | 45 V / 30 V | 100 mA | **C - B - E** | Attention : inversé par rapport au 2N3904 ! |
| **`2N2222` (P2N2222A)** | **Excellent** | 40 V | 600 mA | **E - B - C** *(PN2222)* / **C - B - E** *(P2N2222A)* | Vérifier le préfixe (`PN` vs `P2N`) ! |
| **`BC337`** | **Excellent** | 45 V | 800 mA | **C - B - E** | Très robuste |
| **`2N5551`** | **Très bon** | 160 V | 600 mA | **E - B - C** | Très haute tenue en tension |
| **`S8050` / `SS8050`** | Bon | 25 V | 500–1500 mA | **E - B - C** | Convient pour 12 V |
| **`S9013` / `S9014`** | Bon | 25 V / 45 V | 500 / 100 mA | **E - B - C** | Convient (préférer S9014, 45 V) |
| **`C1815` / `C945`** | Bon | 50 V | 150 mA | **E - C - B** | **Attention : Collecteur au centre !** |
| ~~`S9018`~~ | **À ÉVITER** | **15 V** | 50 mA | E - B - C | Transistor RF VHF, marge insuffisante à 12 V |

---

## 5. Circuit LED d'état

Le firmware pilote automatiquement **deux sorties LED synchronisées** :
1. **LED bleue intégrée du Wemos D1 Mini** sur `D4 (GPIO2)` (`LED_BUILTIN`, active-LOW) — aucun câblage supplémentaire requis.
2. **LED externe optionnelle** (pratique si le Wemos est dans un boîtier fermé) sur `D7 (GPIO13)` (active-HIGH) :

```text
  WEMOS D7 (GPIO13) ----[ R_LED : 330 Ω ]----|>| (LED externe 3/5 mm) ---- GND
```

| État visuel de la LED | Signification |
|---|---|
| **Allumée fixe (continu)** | Simulation active sur les **2 canaux** (9 cm + 6 cm) |
| **Clignotement rapide (2 Hz)** | Simulation active sur **1 seul canal** (l'autre ventilateur est à l'arrêt) |
| **Bref flash toutes les 2 s (0,5 Hz)** | Système alimenté et opérationnel, **en attente de signal tach** (0 RPM) |
| **Éteinte en permanence** | Absence d'alimentation (les deux connecteurs ventilateur du Deye sont à 0 V) |

---

## 6. Récapitulatif complet du brochage Wemos D1 Mini V2.3.0

| Broche Wemos | GPIO ESP8266 | Rôle | Pourquoi cette broche ? |
|---|---|---|---|
| **5V** | — | Entrée +5 V depuis Buck DC-DC | Alimente le LDO ME6211 (3,3 V / 500 mA) |
| **3V3** | — | Sortie +3,3 V pour `R_PU1` / `R_PU2` | Référence logique exacte des entrées tach |
| **G** | GND | Masse commune | Référence commune Deye / Noctua / Buck / Q1-Q2 |
| **D1** | GPIO5 | Sortie `OUT_9CM` → `R_B1` → `Q1` | Aucun glitch au boot, aucune contrainte de strapping |
| **D2** | GPIO4 | Sortie `OUT_6CM` → `R_B2` → `Q2` | Aucun glitch au boot, aucune contrainte de strapping |
| **D5** | GPIO14 | Entrée `IN_9CM` ← Noctua 9 cm | Sans contrainte de boot (même tirée à 0 V par un ventilateur arrêté !) |
| **D6** | GPIO12 | Entrée `IN_6CM` ← Noctua 6 cm | Sans contrainte de boot (même tirée à 0 V par un ventilateur arrêté !) |
| **D4** | GPIO2 | `LED_BUILTIN` (active-LOW) | LED bleue intégrée (pull-up 10 kΩ sur le PCB) |
| **D7** | GPIO13 | `LED_EXT` optionnelle (active-HIGH) | Libre, sans contrainte de boot |
| *D0, D3, D8* | *GPIO16, 0, 15* | **Non utilisés** | Évitent tout risque de blocage au boot (`GPIO0`, `GPIO15`) et l'accès registre lent (`GPIO16`) |
| *TX, RX* | *GPIO1, 3* | **Non utilisés** | Conservés libres pour flashage USB et moniteur série 115 200 bauds |

---

## 7. Nomenclature complète (BOM)

| Réf. | Composant | Valeur / Modèle | Qté | Notes |
|---|---|---|---|---|
| U1 | Microcontrôleur | Wemos D1 Mini V2.3.0 (ESP-12S) | 1 | Flash 4 Mo |
| U2 | Convertisseur Buck DC-DC | Module 5 V ≥ 1 A (MP1584EN / Mini-360 / LM2596) | 1 | À régler à 5,00 V au multimètre avant raccordement |
| D1, D2 | Diodes Schottky OR-ing | **1N5819** (ou SS14 / SB140, 40 V / 1 A) | 2 | Chute ~0,35 V, anti-retour entre connecteurs 9 cm et 6 cm |
| D3 | Diode anti-retour USB *(opt.)* | **1N5819** | 1 | Uniquement si debug USB simultané sous tension (régler Buck à 5,3 V) |
| Q1, Q2 | Transistors NPN | **2N3904** (ou BC547, 2N2222, BC337, 2N5551) | 2 | Collecteur ouvert universel 3,3 V / 5 V / 12 V |
| R_PU1, R_PU2 | Résistances pull-up entrées | **4,7 kΩ** (1/4 W, 1–5 %) | 2 | Pull-up Noctua → 3,3 V |
| R_SER1, R_SER2 | Résistances protection entrées | **1 kΩ** (1/4 W) | 2 | Protection ESD/défaut GPIO |
| R_B1, R_B2 | Résistances de base NPN | **1 kΩ** (1/4 W) | 2 | Saturation franche jusqu'à 26 mA |
| R_PD1, R_PD2 | Résistances pull-down base | **47 kΩ** (1/4 W) | 2 | Maintien bloqué au démarrage |
| C1 | Condensateur électrolytique entrée | **470 µF / 25 V** (Low-ESR, 105 °C) | 1 | Filtrage V_BUS et maintien lors des transitions |
| C3 | Condensateur électrolytique sortie | **470 µF / 10–16 V** (Low-ESR, 105 °C) | 1 | Absorption des pics de courant WiFi (400 mA) |
| C2, C4 | Condensateurs céramiques découplage | **100 nF / 50 V** (X7R) | 2 | Découplage HF au plus près du Buck et du Wemos |
| C_F1, C_F2 | Condensateurs anti-EMI *(opt.)* | **10 nF / 50 V** (céramique) | 2 | Filtre passe-bas matériel sur les entrées tach |
| R_LED, LED1 | LED d'état externe *(opt.)* | **330 Ω** + LED 3/5 mm | 1 | Si boîtier fermé (sinon LED bleue D4 intégrée) |

---

## 8. Procédure de vérification avant mise sous tension (sécurité)

1. **Vérification des masses du Deye (indispensable !)** : Onduleur hors tension, vérifier au multimètre (mode continuité) que les broches `GND` des connecteurs ventilateur 9 cm et 6 cm sont bien reliées ensemble ($\approx 0\;\Omega$). *(Si votre révision matérielle de Deye utilisait une régulation low-side par MOSFET sur le fil GND plutôt qu'une régulation high-side sur le +12V, il ne faudrait pas relier directement les deux GND — vérifier sous tension que les deux GND sont à 0 V par rapport au châssis/masse carte de commande).*
2. **Réglage préalable du Buck DC-DC** : Alimenter le module Buck **seul** en 12 V (sans le Wemos !) et ajuster précisément sa sortie à **5,00 V** (ou **5,30 V** si `D3` est montée).
3. **Vérification du brochage des connecteurs 3 broches** : Contrôler l'ordre des broches (`GND`, `+12V`, `TACH`) sur les connecteurs du Deye par rapport aux fiches Noctua (Noir = GND, Rouge = +12V, Jaune = TACH) avant toute mise sous tension.
4. **Flashage et test sur table** :
   - Dans Arduino IDE, sélectionner : **Outils → Type de carte → ESP8266 Boards → `LOLIN(WEMOS) D1 R2 & mini`** (80 MHz ou 160 MHz, Flash Size 4MB).
   - Téléverser `deye_fan.ino` via USB (Wemos débranché du 12 V).
   - Se connecter au réseau WiFi AP **`Deye-Fan-Ctrl`** (mot de passe par défaut : **`deye1234`**), ouvrir **`http://192.168.4.1`**, vérifier la lecture temps réel des RPM Noctua, ajuster si besoin les ratios et configurer le WiFi domestique (mode STA).
