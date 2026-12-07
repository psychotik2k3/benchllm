# Analyse — strata-qwen3.8-flash-next-iq3-s_medium

**Sources analysées** : `deye_fan/deye_fan.ino`, `README.md`.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Capture GPIO en arithmétique entière et génération par Timer1 à tick fixe.
- Le générateur utilise un accumulateur de phase Q20 et des accès GPIO directs.
- Les divisions 64 bits nécessaires au calcul d'incrément sont déplacées hors de l'ISR Timer1.

### Démarrage / Boot readiness
- Les sorties sont initialisées avant le WiFi.
- Une consigne provisoire nominale est programmée pour éviter un zéro RPM durant l'acquisition.

### Génération sortie / Timer1
- Deux accumulateurs indépendants permettent deux fréquences distinctes.
- Le reste fractionnaire est conservé, évitant la dérive moyenne de fréquence.

### Fidélité au protocole tachymétrique / Fail-safe
- Les 2 impulsions/tour, le calcul `période / ratio` et les deux canaux sont correctement compris.
- Plage de période, anti-rebond, EMA entière et timeout d'entrée sont présents.

### WiFi / Réseau
- AP permanent + STA, reconnexion périodique, `WiFi.persistent(false)` et sommeil radio désactivé.

### Gestion mémoire / HEAP
- Page en PROGMEM ; aucune allocation ni flottant dans les ISR.

### Interface Web
- Interface complète avec ratios, modes, RPM, état de perte de signal et protection des champs en cours d'édition.

### Persistance / Stockage
- Magie, version et CRC16 sont prévus.

### Documentation hardware/code
- Le document sépare un tach par paire, les pull-ups 3,3 V et les sorties collecteur ouvert.
- OR-ing Schottky, alimentation abaisseur et résistances base-émetteur sont décrits.

### Qualité de code générale (positif)
- **Structure / organisation** : `Channel`, configuration et responsabilités nettement identifiées.
- **Lisibilité / nommage** : unités et format Q documentés.
- **Commentaires / documentation inline** : architecture et compromis détaillés.
- **Gestion d'erreurs / robustesse** : bornes, timeout et mode dégradé explicites.
- **Duplication / DRY** : état factorisé sur deux canaux.
- **Respect des conventions C++/Arduino** : échanges ISR/loop limités à des mots atomiques.
- **Complexité / maintenabilité** : moteur compact malgré une interface riche.
- **Sécurité basique** : longueurs de champs bornées.
- **Testabilité** : calculs isolables, mais aucun test fourni.

---

## ❌ Points techniques négatifs

### Temps-réel / ISR (majeur)
- [majeur] Le code configure directement Timer2 (`T2V`, `T2C`, `T2L`) en affirmant qu'il n'est jamais utilisé par le core — impact : conflit possible avec le SDK/core ESP8266 et comportement dépendant de version non démontré.
- [majeur] Timer1 reste une interruption CPU masquable malgré les affirmations d'indépendance totale — impact : WiFi ou flash peuvent retarder des ticks.

### Fidélité au protocole tachymétrique / Fail-safe (critique)
- [critique] Après perte du tach, `simActive` passe à faux mais l'incrément de phase et la dernière consigne ne sont pas annulés ; le commentaire exige explicitement de continuer à émettre — impact : un ventilateur réellement bloqué reste présenté indéfiniment comme tournant.
- [majeur] La consigne provisoire de 4 500 RPM est émise avant toute preuve de rotation — impact : un ventilateur absent dès le boot est masqué.

### Persistance / Stockage (critique)
- [critique] La CRC est recalculée sur toute la structure, champ CRC inclus ; `configSave()` ne remet pas ce champ à zéro avant le calcul — impact : après une sauvegarde, le calcul de chargement avec CRC mise à zéro ne correspond généralement plus et les réglages sont perdus.

### Démarrage / Boot readiness (majeur)
- [majeur] `g_incA/g_incB` sont calculés avant toute acquisition et activent immédiatement les deux waveforms — impact : comportement fail-safe inversé, choisi pour tromper l'alarme plutôt que refléter l'état réel.

### Documentation hardware/code (majeur)
- [majeur] Le README cite `MT3608` comme abaisseur alors que ce module est boost-only — impact : une réalisation suivant cette option ne produit pas 5 V depuis 12 V.
- [majeur] Les schémas et le texte se contredisent sur les tach en parallèle et le nombre de transistors de sortie — impact : risque de câblage erroné.

### WiFi / Sécurité (majeur)
- [majeur] Interface sans authentification ni CSRF, clé AP fixe — impact : modification distante des ratios, du mode hold et des identifiants.

### Qualité de code générale (négatif)
- [majeur] Le format persistant n'est pas testé par un aller-retour save/reload — impact : défaut CRC central non détecté.
- [mineur] Le sketch monolithique dépasse largement ce qui est aisément vérifiable sans tests.

---

## ⭐ Note globale : 4,0/10 — Bon moteur numérique, fail-safe et persistance incompatibles avec la production
L'accumulateur de phase est intéressant, mais le maintien permanent d'une vitesse après panne, le Timer2 risqué et la CRC cassée sont déterminants.

## ⭐ Note qualité de code : 7,2/10 — Architecture soignée avec deux invariants majeurs manqués
Le code est structuré et techniquement ambitieux ; l'absence de tests a laissé passer une persistance non fonctionnelle et une politique de panne dangereuse.
