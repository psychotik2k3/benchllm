# Analyse — openfox_strata_qwen3.8-flash-next-iq3_s_medium

**Sources analysées** : `deye_fan/deye_fan.ino`, `deye_fan/README.md`.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Les ISR d'entrée sont courtes, en IRAM, et mesurent des périodes par soustraction modulo.
- L'ordonnanceur utilise des échéances absolues et limite le nombre de bascules de rattrapage.

### Génération sortie
- Deux états d'émission indépendants et accès GPIO W1TS/W1TC lorsqu'ils sont disponibles.
- Les modes ratio, relais et RPM fixe sont clairement séparés.

### Fidélité au protocole tachymétrique / Fail-safe
- Deux PPR, timeout, mode hold optionnel et bornes de demi-période.
- Le document avertit correctement de ne pas mettre les deux tach d'une paire en parallèle.

### Filtres / Signal
- Lissage exponentiel 7/8 et clamp de fréquence.

### WiFi / Réseau
- AP+STA, portail captif, mDNS et sommeil désactivé.

### Interface Web
- Interface riche avec ratios, modes, RPM fixes, hold et diagnostics.

### Persistance / Stockage
- CRC16 calculée avec `offsetof(Config, crc)`.

### Documentation hardware/code
- Schéma d'alimentation, entrées NPN, sorties collecteur ouvert et nomenclature détaillés.

### Qualité de code générale (positif)
- **Structure / organisation** : sections fonctionnelles claires.
- **Lisibilité / nommage** : noms français cohérents.
- **Commentaires / documentation inline** : architecture et modes bien expliqués.
- **Gestion d'erreurs / robustesse** : bornes et CRC.
- **Duplication / DRY** : traitements factorisés dans des tableaux de deux canaux.
- **Respect des conventions C++/Arduino** : mots partagés volatiles.
- **Complexité / maintenabilité** : fonctionnalités nombreuses dans un seul fichier.
- **Sécurité basique** : tailles de chaînes bornées.
- **Testabilité** : diagnostics intégrés, aucun test automatisé.

---

## ❌ Points techniques négatifs

### Compilation (critique)
- [critique] Le sketch inclut `<WebServer.h>` et instancie `WebServer`, API ESP32, au lieu de `<ESP8266WebServer.h>` / `ESP8266WebServer` — impact : compilation ESP8266 probablement impossible telle quelle.

### Temps-réel / ISR (critique)
- [critique] Aucun Timer1 n'est configuré. `emetteur()` n'est appelé que depuis les fronts d'entrée et `loop()` — impact : la position des fronts de sortie dépend directement des requêtes HTTP, du WiFi et des écritures flash.
- [majeur] L'ordonnanceur peut rattraper jusqu'à huit bascules dans un seul appel — impact : après un retard, une rafale de fronts artificiels peut être produite.
- [majeur] Le verrou de réentrance est un simple octet sans primitive atomique — impact : un appel ISR survenant pendant `loop()` est abandonné, ajoutant une latence non bornée.

### Fidélité au protocole tachymétrique / Fail-safe (majeur)
- [majeur] Le premier front calcule une période depuis zéro — impact : une valeur artificielle peut entrer dans l'état avant qu'une seconde référence existe.
- [majeur] `hold` est actif par défaut — impact : une panne réelle continue d'être présentée avec la dernière vitesse, potentiellement sans limite de temps.
- [majeur] `HALF_MAX_US=16000` impose au moins environ 937 RPM équivalents — impact : les faibles vitesses réelles ne peuvent jamais être reproduites.

### WiFi / Sécurité (majeur)
- [majeur] Mots de passe affichés en clair dans la page et aucune authentification/CSRF — impact : secrets exposés et réglages modifiables par tout client.

### Documentation hardware/code (majeur)
- [majeur] Le README prétend une isolation galvanique avec des NPN à masse commune et affirme à tort que GPIO12 haut au boot force la flash à 1,8 V — impact : documentation de sécurité incorrecte.
- [mineur] Des affirmations de « dérive rigoureusement nulle » masquent un jitter directement lié à `loop()`.

### Qualité de code générale (négatif)
- [critique] Le titre annonce une architecture temps réel isolée sans périphérique de cadence autonome — impact : divergence majeure entre conception annoncée et implémentation.
- [mineur] Usage intensif de `String` pour une page de plus de 5 kB — impact : fragmentation possible.

---

## ⭐ Note globale : 1,5/10 — Pas de Timer1 et compilation cible douteuse
L'ordonnanceur à échéances est intéressant, mais il dépend entièrement de `loop()`/des fronts d'entrée et le serveur Web emploie la mauvaise API de plateforme.

## ⭐ Note qualité de code : 5,8/10 — Riche et lisible, mais architecture annoncée non implémentée
La structuration est correcte ; la plateforme et le mécanisme de cadence n'ont manifestement pas été validés par compilation ou mesure.
