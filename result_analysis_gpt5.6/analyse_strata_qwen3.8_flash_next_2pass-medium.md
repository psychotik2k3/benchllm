# Analyse — strata_qwen3.8_flash_next_2pass-medium

**Sources analysées** : `deye_fan.ino`, `README.md`.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Intention de regrouper acquisition, filtrage et émission dans un tick Timer1 de 50 µs.
- Aucun flottant n'est utilisé dans la machine d'état ISR.

### Filtres / Signal
- Deglitch, médiane de huit périodes, EMA, timeout et mode de défaut « trapped ».

### Interface Web
- Interface très riche : ratio, PPR, modes OFF/SIM/BYPASS, WiFi et diagnostics.

### Persistance / Stockage
- Deux slots LittleFS et CRC16 sont prévus.

### Documentation hardware/code
- Le document couvre alimentation, entrées NPN, sorties collecteur ouvert et bypass.

### Qualité de code générale (positif)
- **Structure / organisation** : sections détaillées et états de canal explicites.
- **Lisibilité / nommage** : noms et commentaires abondants.
- **Commentaires / documentation inline** : intentions de machine d'état documentées.
- **Gestion d'erreurs / robustesse** : nombreux garde-fous conceptuels.
- **Duplication / DRY** : boucle commune sur deux canaux.
- **Respect des conventions C++/Arduino** : types bornés et données volatiles.
- **Complexité / maintenabilité** : complexité très élevée dans un seul fichier.
- **Sécurité basique** : aucune authentification.
- **Testabilité** : aucun test ou preuve de build.

---

## ❌ Points techniques négatifs

### Compilation (critique)
- [critique] Le code utilise `timer1_init()`, `GPO_SET_SET`, `GPO_SET_CLEAR`, `bit()` et `GPIO_INPUT_REG()` sans démontrer qu'ils existent sur le core ESP8266 ciblé — impact : compilation très probablement impossible telle quelle.

### Génération sortie / Timer1 (critique)
- [critique] `outStop()` met le GPIO à HIGH en affirmant bloquer le NPN ; un NPN émetteur à GND conduit au contraire avec une base HIGH — impact : la ligne tach Deye reste tirée au niveau bas à l'arrêt.
- [critique] En mode SIM, `ema` est déjà exprimé en ticks de 50 µs, mais la formule multiplie encore par `TICK_US` — impact : période de sortie environ 50 fois trop longue.
- [critique] La machine d'état utilise LOW comme impulsion côté GPIO alors que l'étage NPN inverse ce niveau — impact : polarité physique opposée à celle commentée.

### Persistance / Stockage (critique)
- [critique] `sizeof(Config)-2` inclut les deux octets CRC à cause du padding final de la structure — impact : la CRC sauvegardée est recalculée sur elle-même et les slots échouent généralement au rechargement.
- [majeur] Les deux slots sont réécrits dans la même opération — impact : une coupure peut corrompre les deux copies et aucun numéro de génération ne choisit la plus récente.

### Fidélité au protocole tachymétrique / Fail-safe (majeur)
- [majeur] Après perte d'entrée, la documentation choisit de conserver indéfiniment le dernier RPM — impact : panne réelle masquée.
- [majeur] Le seuil `TRAP_PERIOD_TICKS=6000` correspond à une période de 300 ms et classe comme « trop rapide » toutes les périodes normales de ventilateur — impact : après huit fronts normaux, le canal est piégé et coupé.

### Temps-réel / ISR (majeur)
- [majeur] Médiane, tri et division sont effectués dans une ISR à 20 kHz — impact : budget temporel élevé et non mesuré.
- [majeur] Réarmement one-shot au début de l'ISR par rapport à `now`, pas à une échéance absolue — impact : latence d'entrée ISR ajoutée à chaque tick.

### Documentation hardware/code (majeur)
- [majeur] `MT3608` est proposé comme abaisseur alors qu'il s'agit d'un convertisseur boost — impact : alimentation 12 V → 5 V impossible avec ce choix.
- [majeur] La documentation de polarité contredit l'étage NPN réel.

### WiFi / Sécurité (majeur)
- [majeur] AP ouvert par défaut et routes sans authentification/CSRF — impact : paramètres critiques modifiables à distance.

### Qualité de code générale (négatif)
- [critique] Plusieurs erreurs indépendantes de compilation, unité et polarité montrent que le livrable n'a pas été exécuté.
- [majeur] Les affirmations « aucun effet flash/WiFi » sont non démontrées et techniquement excessives.

---

## ⭐ Note globale : 0,5/10 — Non compilable et fréquence/polarité fondamentalement fausses
Même en corrigeant les API, la période serait environ 50 fois trop lente et l'étage NPN serait commandé à l'envers.

## ⭐ Note qualité de code : 5,0/10 — Conception ambitieuse sans validation élémentaire
La structure et les commentaires sont travaillés, mais trop d'invariants centraux sont incorrects pour considérer le code robuste.
