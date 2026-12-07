# Analyse — strata_inkling2_mini_sq10

**Sources analysées** : `deye_fan.ino`, `schematic/schematic.md`.

---

## ✅ Points techniques positifs

### Persistance / Stockage
- Une CRC16 et une version de configuration sont prévues.

### WiFi / Réseau
- AP+STA et champs persistants sont envisagés.

### Interface Web
- Page simple avec ratios, RPM et paramètres réseau.

### Documentation hardware/code
- Le schéma reconnaît le besoin d'un buck, d'un OR-ing et de sorties NPN collecteur ouvert.

### Qualité de code générale (positif)
- **Structure / organisation** : sections fonctionnelles séparées.
- **Lisibilité / nommage** : noms compréhensibles.
- **Commentaires / documentation inline** : intention globale claire.
- **Gestion d'erreurs / robustesse** : CRC prévue.
- **Duplication / DRY** : beaucoup de duplication entre canaux.
- **Respect des conventions C++/Arduino** : variables ISR déclarées volatiles.
- **Complexité / maintenabilité** : taille modérée.
- **Sécurité basique** : aucune authentification.
- **Testabilité** : aucune preuve de build.

---

## ❌ Points techniques négatifs

### Compilation (critique)
- [critique] `timer_set_alarm()` et `timer_attachInterrupt()` avec un identifiant Timer0 ne sont pas des API Arduino ESP8266 valides — impact : le sketch ne compile pas pour la carte demandée.

### Acquisition tach (critique)
- [critique] `captureTach()` scrute seulement si le niveau GPIO est HIGH et recompte ce niveau à chaque tour de loop — impact : un plateau haut produit des milliers de faux fronts ; la période mesurée reflète la vitesse de loop, pas le ventilateur.
- [critique] Aucun `attachInterrupt()` n'est configuré malgré les compteurs présentés comme des fronts matériels.
- [majeur] Le code suppose une impulsion par tour alors que les Noctua fournissent normalement deux impulsions/tour — impact : RPM affichés et simulés doublés.

### Génération sortie (critique)
- [critique] Une ISR à 1 MHz exécutant `digitalWrite()` deux fois est irréaliste sur ESP8266 — impact : saturation CPU/watchdog même si l'API timer était corrigée.
- [majeur] Aucun timeout n'arrête une ancienne période après disparition du tach — impact : dernière vitesse maintenue indéfiniment.

### Interface Web (critique)
- [critique] Les handlers existent mais aucune route n'est enregistrée et `server.begin()` n'est jamais appelé — impact : aucune interface Web accessible.

### Persistance / Stockage (majeur)
- [majeur] Le mot magique écrit comme `int` à l'offset 0 chevauche la version écrite à l'offset 2 — impact : format EEPROM incohérent et dépendant de la taille des types.
- [majeur] Les ratios peuvent devenir zéro via le formulaire — impact : division par zéro dans la conversion de période.

### Documentation hardware/code (majeur)
- [majeur] Le schéma d'entrée alternatif relie de manière ambiguë base, collecteur et GPIO et ne constitue pas un circuit reproductible.
- [majeur] Il est affirmé que le tach Noctua est à 12 V alors qu'il s'agit d'une sortie collecteur ouvert à rappeler localement.

### WiFi / Sécurité (majeur)
- [majeur] Mots de passe en clair dans la page et aucune authentification.

### Qualité de code générale (négatif)
- [critique] Les fonctions centrales ne sont ni connectées aux périphériques ni compatibles avec la plateforme — impact : artefact non exécutable.
- [majeur] Une affectation de période est dupliquée immédiatement, signe d'absence de revue.

---

## ⭐ Note globale : 0,2/10 — Ni acquisition réelle, ni timer valide, ni serveur actif
Le sketch ne peut ni compiler ni mesurer un tach correctement, et son interface n'est jamais démarrée.

## ⭐ Note qualité de code : 2,8/10 — Intention lisible, intégration inexistante
Quelques blocs sont organisés, mais les API, le câblage logique et les appels de setup n'ont pas été vérifiés.
