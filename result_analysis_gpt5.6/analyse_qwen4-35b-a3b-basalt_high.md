# Analyse — qwen4-35b-a3b-basalt_high

**Sources analysées** : `deye_fan.ino`, `schema_electronique.md`.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Les ISR GPIO ne font que compter les fronts.
- Les deux sorties utilisent le moteur waveform Timer1/NMI du core ESP8266 et peuvent avoir des fréquences distinctes.

### Démarrage / Boot readiness
- Les sorties sont mises à LOW, donc les NPN de sortie restent bloqués.
- Le WiFi fonctionne en AP+STA et l'absence de STA n'empêche pas l'AP.

### Génération sortie / Timer1
- `startWaveformClockCycles()` génère deux waveforms continues indépendantes.
- La formule de fréquence à 2 impulsions/tour et le rapport cyclique 50 % sont corrects en régime établi.

### Fidélité au protocole tachymétrique / Fail-safe
- Les compteurs de fronts sont rapportés au temps réellement écoulé sur chaque fenêtre.
- `stopWaveform()` libère la sortie lorsque la fenêtre ne contient plus d'impulsion.

### WiFi / Réseau
- AP protégé et STA persistant ; interface et endpoint JSON simples.

### Interface Web
- Ratios, WiFi et RPM des deux canaux sont accessibles et modifiables sans recompilation.

### Persistance / Stockage
- Mot magique et validation de plage des ratios au chargement.

### Documentation hardware/code
- OR-ing Schottky, buck 5 V et sorties NPN collecteur ouvert sont identifiés.

### Qualité de code générale (positif)
- **Structure / organisation** : fonctions distinctes pour mesure, waveform, réseau et stockage.
- **Lisibilité / nommage** : noms compréhensibles et commentaires abondants.
- **Commentaires / documentation inline** : formules tach explicites.
- **Gestion d'erreurs / robustesse** : ratios EEPROM bornés.
- **Duplication / DRY** : duplication modérée entre deux canaux.
- **Respect des conventions C++/Arduino** : ISR annotées et variables partagées volatiles.
- **Complexité / maintenabilité** : architecture globalement simple.
- **Sécurité basique** : AP protégé par défaut.
- **Testabilité** : fonctions isolées, mais aucun test fourni.

---

## ❌ Points techniques négatifs

### Temps-réel / ISR (majeur)
- [majeur] Les entrées sont seulement comptées sur des fenêtres d'une seconde — impact : quantification grossière, première consigne tardive et réaction au changement/stall pouvant prendre environ une seconde.
- [majeur] Le moteur waveform repose sur une API interne du core et l'affirmation « bords placés matériellement » est fausse : une NMI CPU pilote les GPIO — impact : l'isolation absolue WiFi n'est pas démontrée.

### Démarrage / Boot readiness (majeur)
- [majeur] Un `delay(2000)` bloque le setup avant le démarrage du serveur et avant toute mise à jour de waveform — impact : zéro tach simulé pendant au moins deux secondes, puis encore jusqu'à la première fenêtre de mesure.

### Filtres / Signal (majeur)
- [majeur] Aucun filtre de période, validation de plage ou rejet de glitch n'est appliqué — impact : une rafale parasite modifie directement le comptage de la fenêtre.

### Persistance / Stockage (majeur)
- [majeur] La configuration n'a ni CRC ni version ; seules la magie et les bornes des ratios sont vérifiées — impact : SSID/mot de passe partiellement corrompus peuvent être utilisés.
- [majeur] `saveConfig()` copie `WiFi.SSID()` et `WiFi.psk()` plutôt que systématiquement les valeurs soumises — impact : après échec de connexion ou sauvegarde de ratios, des identifiants anciens/vides peuvent remplacer ceux attendus.

### WiFi / Sécurité (majeur)
- [majeur] Les routes de configuration ne sont ni authentifiées ni protégées contre CSRF — impact : tout client du LAN peut changer ratios et réseau.

### Documentation hardware/code (majeur)
- [majeur] Le schéma d'entrée mélange le tach Noctua, la base du NPN et le GPIO collecteur de façon ambiguë, puis parle d'« isolation galvanique » avec un NPN à masse commune — impact : câblage difficile à reproduire et affirmation électrique incorrecte.
- [mineur] Aucune résistance base-émetteur n'est clairement imposée aux sorties — impact : risque de conduction fugace au boot.

### Qualité de code générale (négatif)
- [majeur] Les ratios acceptés par le POST descendent à 0,1 alors que les commentaires et autres bornes divergent — impact : règles de validation incohérentes.
- [mineur] HTML construit par concaténations `String` à chaque requête — impact : fragmentation du heap à long terme.
- [mineur] Aucun build cible ni test de waveform/stall n'est fourni.

---

## ⭐ Note globale : 5,4/10 — Base fonctionnelle mais lente et insuffisamment sûre
Les sorties indépendantes et les mathématiques de base sont plausibles, mais la mesure à la seconde, le boot bloquant, la persistance faible et le schéma d'entrée limitent fortement le déploiement.

## ⭐ Note qualité de code : 6,7/10 — Lisible, mais validation et preuves insuffisantes
Le sketch est organisé et compréhensible ; plusieurs incohérences de persistance, sécurité et documentation empêchent une note supérieure.
