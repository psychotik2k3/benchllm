# deye_fan — Simulateur de tachymetre Deye / Noctua (Wemos D1 mini)

- `deye_fan.ino` — code Arduino complet (carte **LOLIN(WEMOS) D1 mini**, core ESP8266).
- Schema complet ci-dessous (alimentation, entrees, sorties).

## Rappels de donnees constructeurs

| Ventilateur | Taille | RPM nominal max (12 V) | Tach |
|---|---|---|---|
| NMB 09225VE-12N-CU (origine) | 92 mm | ~2650 | 2 impulsion/tour |
| NMB 06025VE-12N-CL (origine) | 60 mm | ~4900 | 2 impulsion/tour |
| Noctua NF-A9 FLX | 92 mm | 1600 (1250 / 1050 avec LNA) | 2 impulsions/tour, collecteur ouvert |
| Noctua NF-A6x25 FLX | 60 mm | 3200 (2500 / 1800 avec LNA) | 2 impulsions/tour, collecteur ouvert |

Ratios utiles indicatifs : CH1 (9 cm) ≈ 2650/1600 ≈ **1,65** ; CH2 (6 cm) ≈ 4900/3200 ≈ **1,55**.
Reglables finement via l'interface web (0,10 a 10,00, pas 0,05), **Q8** en EEPROM.

## Brochage ESP8266 (Wemos D1 mini)

| Fonction | Broche Wemos | GPIO |
|---|---|---|
| Tach entree CH1 (Noctua 9 cm) | D1 | 5 |
| Tach entree CH2 (Noctua 6 cm) | D2 | 4 |
| Tach sortie CH1 (vers Deye 9 cm) | D5 | 14 |
| Tach sortie CH2 (vers Deye 6 cm) | D6 | 12 |
| LED statut | D7 | 13 |
| Alim +5 V | 5V (broche VUSB/5V) | — |
| Masse commune | G | — |

## Schema electronique complet

### 1) Alimentation — deux rails 12 V non synchrones, OR de diodes Schottky

Les deux connecteurs ventilateurs du Deye peuvent etre alimentes a des moments
differents et a des tensions legerement differentes. On les combine sans
qu'un rail alimente l'autre a travers le Deye :

```
 Connecteur Deye #1 (+12V, GND)          Connecteur Deye #2 (+12V, GND)
        |                                        |
       [F1] Fusible 500mA (facultatif)          [F2] Fusible 500mA
        |                                        |
       |>  D1  Schottky BAT54 / SS14            |>  D2  Schottky BAT54 / SS14
        |                                        |
        +----------------+-----------------------+
                         |        (rail OR commun, ~11,4 V)
                       [L1] perle ferrite 600 ohm @100 MHz (anti-bruit Deye)
                         |
                  +------+-------+
                  |              |
                C1 100uF/25V   C2 100nF ceramique
                  |              |
                 GND            GND
                  |
          +-------+--------+
          |  Buck abaisseur|   MP1584EN / LM2596-ADJ  (ou D1 mini si VIN
          |  12 V -> 5 V   |    regle sur 5,0 V)      acceptait 12 V, mais le
          +-------+--------+    LDO embarque du D1 mini est limite ~6 V :
                  |              un buck externe est la solution propre)
                  +-----> broche "5V" du Wemos D1 mini
```

- Chaque diode Schottky bloque le retour d'un rail vers l'autre (les deux
  connecteurs ne sont pas relies entre eux).
- Le GND des deux connecteurs Deye, le GND du buck et le GND du Wemos sont
  **tous relies ensemble** (masse unique de l'installation).
- Pas de LDO 7805 direct : (12−5)×0,4 A = 2,8 W de chaleur inutile ; le buck
  rend l'installation propre et fraiche.

### 2) Entrees tach — Noctua (collecteur ouvert) -> ESP8266 (3,3 V)

Le tach Noctua est un collecteur ouvert : il a besoin d'un pull-up cote ESP.
La serie 1k + 100n forme un passe-bas RC (~16 kHz) qui, cumule au filtrage
logiciel (anti-rebond 500 us + mediane de 3), immunise la mesure contre les
glitches. La tension du Deye sur sa propre broche tach n'a **aucune**
influence sur cette entree.

```
  Noctua 9 cm                     Noctua 6 cm
  pin tach (blanche)              pin tach (blanche)
      |                                |
     [R1] 1k                           [R3] 1k
      |                                |
      +---+--------+     +-------------+---+
      |   |        |     |     |           |
     C3 100n     R5 10k C4 100n          R6 10k
      |   |        |     |     |           |
     GND  +---> D1 (GPIO5, entree)        +---> D2 (GPIO4, entree)
              R5: pull-up 10k vers 3V3        R6: pull-up 10k vers 3V3
```

Valeurs : pull-up **10k vers 3,3 V** (compatible 5 V tolere par l'ESP si
besoin), serie **1 k**, filtre **100 nF** -> fc ≈ 1/(2pi·1k·100n) ≈ 1,6 kHz
assez large pour 4900 RPM (163 Hz de tach) et assez etroit pour les pics.

### 3) Sorties tach — ESP8266 -> Deye (tension inconnue : 3,3 / 5 / 12 V)

Le Deye possede son propre pull-up interne sur la broche tach (vers sa
logique 3,3/5/12 V). On se contente d'un **collecteur ouvert NPN** a cote du
Deye : le Deye tire lui-meme la ligne a sa tension ; le transistor ne voit
que cette tension (BC547 : Vceo 45 V, largement suffisant pour 12 V).
Identique pour les trois cas, **sans modification materielle**.

```
  Connecteur Deye #1              Connecteur Deye #2
  pin tach (vers MCU Deye)        pin tach (vers MCU Deye)
      |                                |
      +---+-----> collecteur Q1        +---+-----> collecteur Q2
      |   |      BC547 / 2N2222        |   |      BC547 / 2N2222
     [R2] 4,7k                       [R4] 4,7k
      |   |                                |
      |   +---> emitter ---> GND           +---> emitter ---> GND
      |
      +---> D5 (GPIO14, sortie 3,3 V)     +---> D6 (GPIO12)

  GPIO HIGH  -> Q1 conduit  -> broche tach Deye au GND (niveau bas)
  GPIO LOW   -> Q1 bloque    -> broche tach Deye tiree par son pull-up interne
```

La base via 4,7 k limite Ib a ~0,6 mA (3,3 V) — largement suffisant en
saturation pour tirer un pull-up interne 4,7k-10k du Deye a 12 V.

### 4) LED de statut

```
  D7 (GPIO13) ---[R7] 330 ohm---|>--- GND     (LED rouge/verte 3 mm)
```

- LED **allumee** : au moins un canal recoit un tach valide -> simulation active.
- LED **eteinte** : aucun tach valide recu (<0,5 s a 2 s) -> en attente.

## Guarantee d'isolation temps reel

| Menace | Parade |
|---|---|
| Requetes HTTP / WiFi | Mesure et generation 100 % en ISR `IRAM_ATTR`, jamais dans `loop()` |
| `millis()` lent (overflows) | ISR utilisent `system_get_time()` brut (microsecondes materielles) |
| Timer logiciel OS (delai variable) | **timer1 materiel** ESP8266, one-shot, echeances absolues |
| modem-sleep (DTIM) | `WiFi.setSleep(false)` |
| Glitches / EMI Deye | RC 1k/100n + anti-rebond 500 us + mediane de 3 periodes |
| Derive de frequence | Calcul en entier 32 bits, demi-periode = `periode/2 × 256/ratio` |

## Compilation / utilisation

1. Arduino IDE -> Board **LOLIN(WEMOS) D1 Mini (ESP-12S)**, flash 4 MB.
2. Televerser `deye_fan.ino`, alimenter le Wemos depuis les connecteurs ventilateurs.
3. Rejoindre le reseau WiFi **`DeyeFan-Config`** (mot de passe `deyefan123`) ou
   l'IP STA affichee, ouvrir `http://192.168.4.1` (AP) ou l'IP STA.
4. Regler les ratios CH1/CH2 (sauvegarde EEPROM immediate), configurer le
   WiFi STA (persistant). Les deux modes AP + STA coexistent.
