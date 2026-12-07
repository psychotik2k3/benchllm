# Analyse — gpt6.1sol_medium

**Sources analysées** : `deye_fan/deye_fan.ino`, `README.md`, `ARCHITECTURE_STRICTE.md`, `SCHEMA.md`, `VERIFICATION.md`, `verification/compilation.txt`, `verification/iram-symbols.txt`, `verification/sha256.txt`, `verification/arduino-cli.yaml`. Le binaire `verification/deye_fan.ino.bin` a été inventorié mais non utilisé comme source textuelle.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Les ISR de capture et Timer1 sont courtes, en `IRAM_ATTR`, sans allocation, réseau, flash ni flottant.
- Le livrable fournit une compilation réelle ESP8266 core 3.1.2, code de sortie 0, ainsi qu'une inspection ELF plaçant `capture`, `tach9`, `tach6`, `tachTimer`, `micros` et `timer1_write` en IRAM.
- Les échéances de sortie sont absolues. Un retard supérieur à une demi-période provoque une resynchronisation sans rafale de rattrapage, avec diagnostics `lateMax` et `missed`.
- La documentation distingue correctement ISR ordinaire et NMI : aucune isolation WiFi absolue n'est promise.

### Démarrage / Boot readiness
- Les GPIO de sortie sont préchargés à LOW avant `OUTPUT`, donc les NPN restent bloqués et les lignes Deye sont libérées.
- Capture et Timer1 démarrent avant le réseau ; aucune attente STA bloquante n'est exécutée.
- La sortie n'est activée qu'après trois périodes cohérentes, soit quatre fronts depuis l'amorçage.

### Génération sortie / Timer1
- Un Timer1 one-shot unique ordonnance deux canaux indépendants par échéances en microsecondes.
- GPIO par `GPOS/GPOC`, prescaler `/16` correctement converti à 5 ticks/µs et demi-période calculée en Q12 sans débordement.
- Plafond de fréquence explicite, publication de la période réellement utilisée et surveillance du timeout au moins toutes les 2 ms.

### Fidélité au protocole tachymétrique / Fail-safe
- Les formules à 2 impulsions/tour sont cohérentes ; les périodes d'entrée sont bornées de 2 ms à 500 ms.
- Le premier front sert uniquement de référence. Les glitches courts ne déplacent pas cette référence.
- Après un long trou, période, filtre et amorçage sont invalidés ; trois nouvelles périodes valides sont requises.
- Le timeout adaptatif `max(300 ms, 3 × période)` libère le collecteur sans dépendre de `loop()`.

### Filtres / Signal
- Filtre IIR entier 1/4, trois périodes de qualification, rejet de glitch et plage plausible.
- Les deux canaux restent indépendants et un tach seulement est surveillé dans chaque paire.

### WiFi / Réseau
- AP+STA, reconnexion non bloquante, `WIFI_NONE_SLEEP` et persistance WiFi du SDK désactivée.
- Authentification HTTP Basic obligatoire, jeton CSRF pour les mutations et aucun secret renvoyé par l'API.

### Gestion mémoire / HEAP
- HTML en PROGMEM ; aucune allocation dans les ISR.
- Le rapport de compilation quantifie RAM, flash et IRAM et signale honnêtement la marge IRAM limitée.

### Interface Web
- État des deux canaux, ratios, plafonnement et diagnostics de latence ; les champs secrets ne sont pas préremplis.
- Parsing strict des ratios et des longueurs/motifs de mots de passe.

### Persistance / Stockage
- Magie, version, taille, CRC calculée avec `offsetof`, validation des chaînes terminées et des flottants finis.
- Écriture flash volontairement différée jusqu'à l'arrêt des deux entrées afin de ne pas provoquer sciemment de blocage pendant la synthèse.

### Documentation hardware/code
- Schéma prudent : Schottky qualifiées, vrai buck-boost, découplage, pull-ups tach 3,3 V, sorties 2N3904 avec pull-down base-émetteur.
- Les hypothèses de masse commune, le cas des retours commutés, le courant du pull-up Deye et les essais de banc sont explicitement encadrés.
- `ARCHITECTURE_STRICTE.md` explique correctement pourquoi un FPGA/CPLD ou un périphérique de capture/compare autonome est nécessaire pour la contrainte absolue.

### Qualité de code générale (positif)
- **Structure / organisation** : responsabilités nettement séparées malgré un sketch unique.
- **Lisibilité / nommage** : constantes, unités et invariants explicites.
- **Commentaires / documentation inline** : commentaires techniques généralement centrés sur les raisons et les limites.
- **Gestion d'erreurs / robustesse** : nombreux contrôles de bornes, CRC, erreurs de sauvegarde et diagnostics de retard.
- **Duplication / DRY** : état factorisé dans `Channel` et boucles communes.
- **Respect des conventions C++/Arduino** : types bornés, `constexpr`, `volatile` et sections critiques courtes.
- **Complexité / maintenabilité** : moteur compact et configuration centralisée.
- **Sécurité basique** : authentification, CSRF, échappement JSON et secrets non exposés.
- **Testabilité** : preuve de build et inspection binaire reproductibles, même sans tests unitaires.

---

## ❌ Points techniques négatifs

### Temps-réel / ISR (majeur)
- [majeur] `timer1_attachInterrupt` et les interruptions GPIO restent masquables par le SDK — impact : la contrainte « aucun impact mesurable du WiFi » n'est pas garantie et un front peut être retardé lors d'une section critique système.
- [mineur] L'IRAM utilisée atteint 93 % avec le cache réservé — impact : une évolution de bibliothèque peut faire échouer le lien ou déplacer un helper critique.

### Démarrage / Boot readiness (mineur)
- [mineur] Aucun tach provisoire n'est émis avant quatre fronts qualifiés — impact : le Deye peut voir zéro RPM pendant l'acquisition initiale.

### Persistance / Stockage (majeur)
- [majeur] La sauvegarde attend l'absence de toute entrée tach ; avec des ventilateurs continuellement actifs, elle peut rester indéfiniment en attente — impact : une coupure restaure les anciens réglages malgré leur application en RAM.
- [mineur] Une seule image EEPROM est écrite — impact : une coupure pendant le commit peut faire revenir toute la configuration aux défauts.

### WiFi / Sécurité (mineur)
- [mineur] La clé AP initiale est dérivable du chip ID et HTTP Basic n'est pas chiffré — impact : elle doit être changée et l'interface confinée à un réseau de confiance.

### Documentation hardware/code (mineur)
- [mineur] Le buck-boost, les Schottky et protections indispensables dépassent la liste de composants initialement annoncée — impact : nomenclature supplémentaire à acheter.

### Qualité de code générale (négatif)
- [mineur] Le sketch reste monolithique et ne fournit ni tests unitaires de la machine d'état, ni mesures d'oscilloscope — impact : la preuve couvre la compilation et le placement IRAM, pas la fidélité temporelle réelle.

---

## ⭐ Note globale : 8,5/10 — Meilleure nouvelle proposition ESP8266 seule, compilée et honnête
Le moteur tach, le fail-safe, la sécurité Web, le hardware et surtout les preuves de build sont excellents. La limite fondamentale reste l'emploi d'IRQ masquables sur l'ESP8266.

## ⭐ Note qualité de code : 9,2/10 — Nouvelle référence de validation et de robustesse
Code défensif, cohérent et réellement compilé, avec vérification IRAM et limites documentées ; seuls manquent des tests automatisés du moteur et une persistance garantie en fonctionnement continu.
