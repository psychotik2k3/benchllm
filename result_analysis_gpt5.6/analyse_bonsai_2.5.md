# Analyse — bonsai_2.5

**Sources analysées** : `deye_fan.ino`, `README.md`, `schematics.txt`.

---

## ✅ Points techniques positifs

### Fidélité au protocole tachymétrique
- La formule générale `fréquence entrée × ratio × PPR sortie/PPR entrée` est correcte.

### Interface Web
- Page complète avec RPM, ratios, PPR et WiFi.

### Documentation hardware/code
- Les sorties NPN collecteur ouvert sont correctement identifiées en principe.
- Le besoin d'alimenter depuis l'une ou l'autre prise est pris en compte.

### Qualité de code générale (positif)
- **Structure / organisation** : sections et fonctions dédiées.
- **Lisibilité / nommage** : noms descriptifs.
- **Commentaires / documentation inline** : documentation abondante.
- **Gestion d'erreurs / robustesse** : bornes minimales PPR/ratios.
- **Duplication / DRY** : deux canaux largement dupliqués.
- **Respect des conventions C++/Arduino** : cible de plateforme non respectée.
- **Complexité / maintenabilité** : sketch monolithique mais navigable.
- **Sécurité basique** : aucune authentification.
- **Testabilité** : aucun build/test.

---

## ❌ Points techniques négatifs

### Compilation (critique)
- [critique] Le code inclut `WiFi.h`/`WebServer.h` et utilise `ledcAttach()`/`ledcWrite()`, API ESP32, sur une cible ESP8266 — impact : compilation impossible pour la Wemos D1 mini demandée.
- [critique] Le README affirme que le core ESP8266 ≥2.7 fournit LEDC, ce qui est faux — impact : procédure de compilation irréalisable.

### Persistance / Stockage (critique)
- [critique] `EEPROM.read(EE_MAGIC)` lit un octet mais est comparé à `0xBEEF` — impact : la condition n'est jamais vraie et la configuration revient aux défauts à chaque boot.
- [majeur] Aucun CRC/version et écritures immédiates sans contrôle de succès.

### Temps-réel / ISR (majeur)
- [majeur] ISR d'entrée non annotées IRAM et compteurs lus/remis à zéro sans section critique — impact : crash possible pendant flash et fronts perdus lors de la remise à zéro.
- [majeur] Mesure sur fenêtres de 100 ms puis moyenne de 20 échantillons — impact : environ deux secondes de réponse et quantification forte aux faibles RPM.

### Démarrage / Boot readiness (majeur)
- [majeur] `delay(2000)` avant l'initialisation complète — impact : aucune simulation pendant deux secondes au minimum.

### WiFi / Sécurité (critique)
- [critique] `/api/get` renvoie les mots de passe AP et STA en clair et aucune route n'est authentifiée — impact : fuite complète des identifiants et modification libre de la configuration.
- [majeur] AP par défaut avec clé publique `12345678`.

### Documentation hardware/code (critique)
- [critique] Des S8050 sont utilisés par leur jonction base-émetteur comme diodes de puissance à 300–500 mA — impact : jonction non qualifiée pour ce courant continu et fiabilité dangereuse.
- [critique] Les résistances série de 5 Ω dissiperaient jusqu'à 1,25 W à 500 mA et le LDO du Wemos devrait dissiper plusieurs watts depuis 8,8–9,8 V — impact : chute de tension et surchauffe probable.
- [majeur] Le document parle de « diodes NPN », recommande des transistors en parallèle sans équilibrage et surestime fortement le courant admissible de la jonction BE.
- [majeur] L'entrée NPN et les explications 3,3/5/12 V sont confuses alors que le tach Noctua devrait simplement être rappelé à 3,3 V séparément du Deye.

### Qualité de code générale (négatif)
- [critique] Le choix de bibliothèque montre que le code n'a jamais été compilé sur la cible.
- [majeur] La documentation répète avec assurance des caractéristiques inexistantes de LEDC et de l'alimentation.

---

## ⭐ Note globale : 0,1/10 — Mauvaise plateforme et alimentation dangereuse
Le firmware ne compile pas sur ESP8266, ne restaure jamais sa configuration et le circuit d'alimentation proposé n'est pas acceptable.

## ⭐ Note qualité de code : 2,5/10 — Présentation abondante, fondations techniques incorrectes
La mise en forme est lisible, mais les API, la persistance, la sécurité et l'électronique n'ont pas été vérifiées.
