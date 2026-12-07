# Schema electronique - Simulateur tach Deye SUN-8K-SG05LP1

## Vue d'ensemble

Le systeme remplace les ventilateurs d'origine (NMB 06025VE-12N-CL 6 cm et
NMB 09225VE-12N-CU 9 cm) par des Noctua NF-A6x25-FLX et NF-A9-FLX (2 par
canal). Un Wemos D1 Mini lit les signaux tach des Noctua, les multiplie par
un ratio configurable par canal, et reemets vers l'onduleur un signal tach
simule. Le ratio se regle depuis l'interface web, sans recompiler ni
modifier le cablage.

Le code complet est dans `deye_fan.ino` (carte LOLIN(WEMOS) D1 mini).

## Alimentation

### Contrainte
Les deux connecteurs ventilateur du Deye ne sont pas forcement alimentes en
meme temps ni a la meme tension. Le Wemos doit etre alimente proprement
depuis ces connecteurs, quel que soit l'etat de l'un ou l'autre.

### Solution : OR-ing de diodes + convertisseur DC-DC

```
Connecteur ventilateur 1 (+12V) --|>|--+--
                           1N5819   |
                                    +---- V_IN (7-15V) --[DC-DC LM2596]-- 5V -- Pin 5V Wemos
Connecteur ventilateur 2 (+12V) --|>|--+     (regle sur 5.0V)
                           1N5819
```

**Details :**
- **D1, D2** : diodes Schottky 1N5819 (1A, 40V), anodes vers les connecteurs,
  cathodes communees vers V_IN. L'OR-ing permet au Wemos de fonctionner si un
  seul connecteur est alimente, et empeche tout retour de courant vers un
  connecteur eteint.
- **DC-DC** : module abaisseur LM2596 (regle sur 5.0V) ou MP1584.
  Entree 7-15V, sortie 5V. La pin 5V du Wemos D1 mini accepte 5V (son
  regulateur embarque fournit les 3.3V du ESP8266). Ne PAS alimenter la pin
  5V avec 12V : le regulateur de la carte n'est pas dimensionne pour.
- **C1** : 100uF/25V + 100nF ceramique sur V_IN (decouplage).
- **C2, C3** : 10uF/10V sur la sortie 5V.
- **F1** : fusible rearmable 500mA sur V_IN (optionnel mais recommande).
- Consommation du Wemos + 2 optocoupleurs : < 300mA. Les ventilateurs Noctua
  (2x NF-A9 ~0.10A + 2x NF-A6x25 ~0.07A) sont alimentes directement par les
  connecteurs du Deye, pas par le Wemos.

## Circuits d'entree (Noctua -> ESP8266)

### Contrainte
Le signal tach Noctua est open-collector (2 impulsions par tour, voir la
documentation Noctua). La broche tach du connecteur Deye cote ventilateur
peut etre a une tension inconnue. Il faut isoler le ESP8266 (logique 3.3V)
de toute tension excessive.

### Solution : optocoupleur PC817

Le tach Noctua est une sortie open-collector : il ne fait que tirer sa ligne
vers GND par impulsions (2 par tour). La LED de l'optocoupleur est
alimentee entre le +12V du connecteur ventilateur et le fil tach ; le
transistor de sortie de l'optocoupleur, en collecteur ouvert, reproduit ce
comportement cote Wemos avec un pull-up 10k vers 3.3V.

Rappel des broches du PC817 (DIP-4, vue de face) :
pin 1 = anode LED, pin 2 = cathode LED, pin 3 = emetteur, pin 4 = collecteur.

Schema du montage par canal (1 = 9 cm, 2 = 6 cm) :

```
Fil +12V ventilateur --[1k]-- Anode PC817 (pin 1)
                              Cathode PC817 (pin 2) --+-- Fil tach Noctua
                                                      |   (sortie open-collector
                                                      |    du ventilateur :
                                                      |    elle tire vers GND
                                                      |    par impulsions)

Collecteur PC817 (pin 4) --+-- GPIO Wemos (D1 canal 1 / D2 canal 2)
                           |
                          [10k] -- +3.3V (pull-up)
                           |
                          [100nF] -- GND (filtrage)

Emetteur PC817 (pin 3) -- GND cote Wemos
```

**Fonctionnement :**
- Le tach Noctua est une sortie open-collector : il ne fait que tirer sa
  ligne vers GND par impulsions (2 par tour).
- La LED de l'optocoupleur est alimentee entre le +12V du connecteur
  ventilateur (via la resistance 1k) et le fil tach : quand le Noctua tire
  le tach vers GND, la LED s'allume, le transistor PC817 conduit, le
  collecteur tire le GPIO vers GND -> front descendant.
- Au repos, la LED est eteinte (les deux de ses bornes sont a ~12V), le
  transistor est coupe, le pull-up 10k remet le GPIO a 3.3V.
- Le GPIO voit donc exactement la meme forme de signal que le tach
  d'origine (fronts descendants), mais en 3.3V et galvaniquement isole.

**Details :**
- **Optocoupleur** : PC817 (ou EL817, LTV-817). Isolation galvanique
  complete. Temps de commutation ~4us : largement suffisant (tach Noctua a
  3000 RPM = 100Hz = periode 10ms).
- **Resistance 1k** : courant LED = (12 - 1.2) / 1000 = 10.8mA a 12V
  (OK, PC817 admet 50mA max). A 5V : 3.8mA. A 3.3V : 2.1mA (marginal :
  passer a 470 ohms si la tension du connecteur est de 3.3V, verifier avec
  un oscilloscope que le front est bien net).
- **Pull-up 10k** vers +3.3V du Wemos.
- **100nF** entre GPIO et GND : filtrage hardware des parasites.
- **Attention** : si un seul des deux connecteurs est alimente, le canal
  correspondant ne voit plus de front (sa LED n'est plus alimentee). Le
  code detecte cette absence (RPM = 0) et arrete la simulation sur ce
  canal - c'est le comportement souhaite.

## Circuits de sortie (ESP8266 -> Deye)

### Contrainte
La tension que le Deye presente sur sa broche tach est inconnue (3.3V, 5V
ou 12V). La sortie du ESP8266 est en 3.3V. Il faut reemettre un signal
compatible sans que la tension du Deye ne detruise le ESP8266.

### Solution : transistor NPN en open-collector

Pour chaque canal (1 et 2) :

```
                         +V_tach_Deye (3.3V / 5V / 12V, inconnu)
                                |
                               [10k]  pull-up (vers la tension du Deye)
                                |
Broche tach Deye -----------+---+----> vers le connecteur Deye
                            |
                           Collecteur Q1/Q2 (BC547)
GPIO Wemos (D5/D6) --[1k]---+ Base
                            |
                           Emetteur -- GND
```

**Details :**
- **Transistor** : NPN BC547 (Vce 45V, Ic 100mA) - ou tout NPN equivalent
  disponible (2N2222, BC337, S8050...). Le BC547 suffit largement.
- **Pull-up 10k** : vers la tension presente sur la broche tach du Deye.
  C'est le Deye lui-meme qui presente cette tension (il lit le tach en
  entree avec un pull-up interne ou externe). La valeur 10k est un
  compromis : front montant assez rapide, charge assez faible pour le Deye.
  Si le Deye a deja un pull-up interne, on peut omettre la resistence
  externe - mesurer d'abord la broche au multimetre.
- **Resistance base 1k** : I_base = (3.3 - 0.7) / 1000 = 2.6mA. Avec un
  hFE d'environ 200, le transistor sature pour Ic jusqu'a 500mA :
  largement suffisant pour quelques mA de pull-up.
- **Fonctionnement** :
  - GPIO HIGH (3.3V) -> transistor sature -> collecteur a GND -> la broche
    tach Deye est tiree a 0V.
  - GPIO LOW -> transistor coupe -> collecteur ouvert -> la broche tach
    Deye est liberee (tiree haut par son pull-up).
  - La tension du Deye (jusqu'a 12V) ne peut jamais atteindre le GPIO :
    le transistor ne fait que tirer vers le bas, comme un open-collector.
- **Logique inversee** : le transistor inverse le signal (GPIO haut =
  sortie basse). Le code ne compense PAS cette inversion : la broche Deye
  voit donc un train d'impulsions en opposition de phase (180 degres) avec
  le tach d'origine. Pour un onduleur qui compte des fronts (descendants ou
  montants), la forme et la frequence sont identiques : le comptage de RPM
  est le meme. Si le Deye exige une phase particuliere, il suffit
  d'inverser `outState1` / `outState2` dans l'ISR, ou de verifier d'abord
  au oscilloscope la forme du signal tach original du NMB.
- **Masse commune** : le GND du Wemos et le GND du Deye doivent etre
  communs (le GND du connecteur ventilateur et le GND tach du Deye sont
  normalement deja communs dans l'onduleur).

## Brochage Wemos D1 Mini

| Pin Wemos | GPIO  | Fonction                  | Connexion                          |
|-----------|-------|---------------------------|------------------------------------|
| D1        | GPIO5 | Entree tach 1 (9cm)       | Collecteur PC817 canal 1           |
| D2        | GPIO4 | Entree tach 2 (6cm)       | Collecteur PC817 canal 2           |
| D5        | GPIO14| Sortie tach simulee 1     | Base BC547 canal 1 (via 1k)        |
| D6        | GPIO12| Sortie tach simulee 2     | Base BC547 canal 2 (via 1k)        |
| D4        | GPIO2 | LED statut                | LED embarquee (active LOW)         |
| 5V        | -     | Alimentation              | Sortie DC-DC 5V                    |
| GND       | -     | Masse                     | Masse commune (Deye, vent., Wemos) |

GPIO4 et GPIO5 sont les broches les plus surres au demarrage du ESP8266
(pas de contrainte de boot) : choix volontaire pour les entrees.
GPIO12/GPIO14 sont des broches SPI libres, sans contrainte de boot.

## Schema complet (synthese)

```
Connecteur vent. 1 (+12V) --|>|--+--
                     1N5819   |
                              +---- V_IN (7-15V) --[LM2596 DC-DC]-- 5V -- Pin 5V Wemos
Connecteur vent. 2 (+12V) --|>|--+      (regle sur 5.0V)
                     1N5819
                              |
                             GND


Canal 1 (Noctua 9cm) :
  +12V connecteur --[1k]-- Anode PC817 (pin 1)
  Cathode PC817 (pin 2) ---- Fil tach Noctua (tire vers GND par impulsions)
  Collecteur PC817 (pin 4) --+-- D1 (GPIO5) Wemos
                             +-- [10k] -- +3.3V
  Emetteur PC817 (pin 3) ---- GND


Canal 2 (Noctua 6cm) :
  +12V connecteur --[1k]-- Anode PC817 (pin 1)
  Cathode PC817 (pin 2) ---- Fil tach Noctua (tire vers GND par impulsions)
  Collecteur PC817 (pin 4) --+-- D2 (GPIO4) Wemos
                             +-- [10k] -- +3.3V
  Emetteur PC817 (pin 3) ---- GND


Sortie 1 (vers Deye) :
  D5 (GPIO14) --[1k]-- Base BC547
                      Collecteur --+-- Broche tach Deye
                                   +-- [10k] -- +V_tach_Deye (3.3/5/12V)
                      Emetteur ---- GND


Sortie 2 (vers Deye) :
  D6 (GPIO12) --[1k]-- Base BC547
                      Collecteur --+-- Broche tach Deye
                                   +-- [10k] -- +V_tach_Deye (3.3/5/12V)
                      Emetteur ---- GND
```

## Composants requis

| Ref | Valeur              | Description                                  |
|-----|---------------------|----------------------------------------------|
| D1, D2 | 1N5819           | Diodes Schottky OR-ing alimentation          |
| U1  | LM2596              | Module DC-DC abaisseur (regle 5V)           |
| U2, U3 | PC817            | Optocoupleurs (entrees tach)                |
| Q1, Q2 | BC547             | Transistors NPN (sorties tach)              |
| R1, R2 | 10k               | Pull-up entrees (vers 3.3V)                 |
| R3, R4 | 10k               | Pull-up sorties (vers tension tach Deye)    |
| R5, R6 | 1k                | Limitation courant LED optocoupleurs        |
| R7, R8 | 1k                | Limitation courant base transistors         |
| C1  | 100uF/25V + 100nF   | Decouplage V_IN                             |
| C2, C3 | 10uF/10V         | Decouplage sortie 5V                        |
| C4, C5 | 100nF             | Decouplage GPIO entrees                     |
| F1  | 500mA               | Fusible rearmable (optionnel)               |

## Notes de securite

1. **Tension 12V** : attention aux courants de court-circuit. Utiliser un
   fusible sur V_IN.
2. **Isolation** : les optocoupleurs isolent le ESP8266 du circuit du Deye.
   Ne jamais connecter un fil tach directement sur un GPIO.
3. **Masse commune** : le GND du Wemos, des ventilateurs et du Deye doivent
   etre communs (sauf si optocoupleur de sortie utilise, auquel cas la
   masse cote Deye peut flotter - mais le GND des ventilateurs doit rester
   commun au GND du Deye).
4. **Mesure prealable** : verifier au oscilloscope (ou au multimetre) la
   tension et la forme du signal tach original du NMB avant de brancher le
   simulateur : niveau haut, forme des fronts, logique (fronts descendants
   ou montants). Adapter la logique du code si besoin.
5. **Mise en service** : demarrer avec ratio = 1.0 (simulation identique au
   tach lu) pour valider le cablage, puis augmenter progressivement le ratio
   jusqu'a la valeur souhaitee (typiquement 1.5 a 3 pour compenser le RPM
   plus bas des Noctua).
6. **Alimentation partielle** : si un seul connecteur ventilateur est
   alimente, le Wemos fonctionne (OR-ing) mais le canal non alimente ne
   voit plus de fronts : le code arrete la simulation sur ce canal (RPM
   emis = 0). Comportement volontaire : ne pas simuler un ventilateur
   arrete.