# Analyse — strata_qwen3.8_flash_next_3pass-medium

**Sources analysées** : `deye_fan/deye_fan.ino`, `deye_fan/README.md`.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Capture GPIO et Timer1 one-shot sont placés en IRAM et utilisent de l'arithmétique entière.
- Le timer choisit l'échéance la plus proche des deux canaux.

### Démarrage / Boot readiness
- Sorties initialisées à LOW, timer et captures démarrés avant le serveur.

### Génération sortie / Timer1
- Deux canaux et deux échéances distinctes, GPIO directs et ratio Q8.
- Demi-période calculée à partir de la période mesurée et du ratio.

### Fidélité au protocole tachymétrique / Fail-safe
- Deux impulsions/tour, bornes de période et timeout sont identifiés.
- Une période très longue invalide le canal et exige de nouvelles mesures.

### Filtres / Signal
- Rejet des glitches et médiane de trois périodes.

### WiFi / Réseau
- AP+STA, portail captif, reconnexion non bloquante et sommeil désactivé.

### Interface Web
- Ratios, WiFi et RPM des deux canaux avec page en PROGMEM.

### Documentation hardware/code
- OR-ing Schottky, buck, pull-ups 3,3 V et sorties NPN correctement identifiés dans l'ensemble.

### Qualité de code générale (positif)
- **Structure / organisation** : sections claires et fonctions dédiées.
- **Lisibilité / nommage** : unités et format Q documentés.
- **Commentaires / documentation inline** : intentions temps réel explicites.
- **Gestion d'erreurs / robustesse** : bornes et reconnexion réseau.
- **Duplication / DRY** : duplication des ISR de canal encore présente.
- **Respect des conventions C++/Arduino** : variables ISR volatiles.
- **Complexité / maintenabilité** : taille raisonnable.
- **Sécurité basique** : longueurs WiFi bornées.
- **Testabilité** : aucun test ou build fourni.

---

## ❌ Points techniques négatifs

### Génération sortie / Timer1 (critique)
- [critique] Quand un canal devient inactif, l'ISR ne force jamais son GPIO à LOW ; elle ne fait que repousser `s_evOut` — impact : si le NPN conduisait au moment du timeout, la ligne Deye reste bloquée au niveau bas indéfiniment.
- [majeur] Après chaque bascule, l'échéance devient `now + half` plutôt que `ancienne échéance + half` — impact : toute latence ISR s'ajoute à la période et crée une dérive cumulative.
- [majeur] `GPIO.out` est une forme d'accès typique ESP32 et sa disponibilité sur ESP8266 n'est pas démontrée — impact : compilation cible incertaine.

### Temps-réel / ISR (majeur)
- [majeur] Les interruptions Timer1/GPIO sont masquables, malgré la promesse de jitter indépendant du WiFi — impact : retard possible sous SDK/flash.

### Filtres / Signal (majeur)
- [majeur] `g_lastEdge` est mis à jour avant de rejeter un glitch court — impact : le prochain intervalle valide est mesuré depuis le parasite et peut être faussé.
- [majeur] La médiane démarre avec deux zéros ; après la première période valide, `g_active=1` mais `g_period=0` — impact : l'ISR peut programmer temporairement la période maximale au lieu d'attendre assez d'échantillons.

### Persistance / Stockage (majeur)
- [majeur] EEPROM sans version, CRC ni validation complète des chaînes et ratios chargés — impact : configuration partiellement corrompue utilisée telle quelle.

### WiFi / Sécurité (majeur)
- [majeur] API de réglage non authentifiée, paramètres passés en GET — impact : tout client peut modifier ratios et identifiants ; les URLs peuvent être journalisées.

### Documentation hardware/code (majeur)
- [majeur] Le README propose BAT54 pour l'OR-ing d'alimentation alors que ce petit signal n'est pas adapté aux pointes WiFi annoncées — impact : chute de tension/échauffement possibles.
- [mineur] Les garanties de latence à 1–2 µs ne sont étayées par aucune compilation ni mesure.

### Qualité de code générale (négatif)
- [majeur] Aucun test de démarrage, stall ou polarité n'a détecté le GPIO figé au timeout.
- [mineur] JSON et configuration sont construits avec `String`, sans échappement complet.

---

## ⭐ Note globale : 2,7/10 — Bonne intention one-shot, fail-safe de sortie cassé
Le canal peut rester physiquement tiré au niveau bas après une perte de signal, et la planification dérive avec la latence ISR. Ces défauts dominent les qualités de structure.

## ⭐ Note qualité de code : 6,4/10 — Lisible et compact, mais non validé
La conception est compréhensible et bien commentée ; plusieurs invariants simples de machine d'état n'ont toutefois pas été testés.
