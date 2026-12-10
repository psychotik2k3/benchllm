# Analyse — gemini_4_neon_medium

**Sources analysées** : [deye_fan.ino](../competitors/gemini_4_neon_medium/deye_fan.ino), [SCHEMA_ELECTRONIQUE.md](../competitors/gemini_4_neon_medium/SCHEMA_ELECTRONIQUE.md).

**Vérification** : sketch recopié sans modification sous `deye_fan/deye_fan.ino`, Arduino CLI 1.3.1, carte `esp8266:esp8266:d1_mini`, cœur 3.1.2, options par défaut et `--warnings all`. **Échec de compilation** : `‘ChannelTelemetry’ does not name a type`. Les observations de comportement ci-dessous décrivent le code, pas un essai du firmware sur carte.

## ✅ Points techniques positifs

### Temps réel / ISR et génération
`handleTachEdge()` horodate les entrées par CCOUNT ; `onTimer1NMI()` gère deux échéances absolues et commande les transistors via `GPOS`/`GPOC`. Le sketch attache bien un gestionnaire NMI au FRC1 : il ne faut pas le confondre avec l'IRQ ordinaire utilisée **en entrée**. La conversion en Q14 utilise un produit 32 bits après décalage et évite division et flottants dans les interruptions.

### Boot, protocole, filtres et fail-safe
Après le chargement EEPROM, les captures et le timer sont configurés avant le réseau. Au démarrage, le premier front sert de référence, le suivant fournit une période ; il peut ensuite falloir attendre le prochain réveil de veille (jusqu'à 50 ms). À 2 PPR, une période de 10 ms donne 3 000 tr/min. Les intervalles < 1 ms n'avancent pas la référence ; les périodes acceptées sont lissées par EMA 1/4. Le watchdog en sortie libère le NPN après 1,5 s sans nouvelle mesure valide, au prochain service du timer.

### WiFi, interface, mémoire et persistance
AP+STA avec tentatives STA espacées, page autonome en flash, deux ratios, lecture des RPM et indication distincte de zéro, une ou deux voies actives. Les SSID sont échappés, les clés ne sont pas renvoyées dans le statut. Le tampon JSON est borné. La configuration EEPROM comprend magie, version et CRC32 ; le CRC final est bien exclu sur la disposition actuelle.

### Documentation hardware
Une entrée 3,3 V par paire (le second tach reste isolé), un NPN par sortie avec rappel de base au repos ; les rails positifs passent par deux Schottky vers un buck 5 V. Le document distingue la tension de rappel du Deye de celle des GPIO et demande la vérification des masses.

### Qualité de code générale (positif)
Le calcul et le service timer sont factorisés par voie ; les constantes donnent leurs unités et les deux étages électriques correspondent aux broches du code. `strlcpy` et `snprintf` bornent les copies. La séparation des gestionnaires HTTP permet de suivre le chemin « réglage → ratio fixe → persistance ».

## ❌ Points techniques négatifs

- [critique] **Pas de firmware généré sur le cœur testé.** Dans le `.ino.cpp` généré, le prototype `static ChannelTelemetry readChannelTelemetry(uint8_t idx);` apparaît avant la définition de `ChannelTelemetry`. Ce n'est pas une bibliothèque manquante. Le défaut d'intégration suffit à empêcher l'usage tel que livré ; il ne rend pas les calculs de période faux.
- [majeur] **Une requête de sauvegarde arrête les deux sorties temporelles.** `saveConfig()` appelle `stopTachTimerNMI()`, `EEPROM.commit()` puis `startTachTimerNMI()`. Aucun niveau de repos n'est forcé pendant la pause : haut ou bas, la demi-période en cours peut être prolongée. La documentation annonce pourtant un jitter inférieur à 1 µs. Aucune durée de pause n'a été mesurée.
- [majeur] **Capture masquable et reprise fragile à la limite du compteur.** Une NMI de sortie ne protège pas `attachInterrupt()` en entrée. À l'arrêt, `primed` et `prevEdgeCycle` ne sont pas périmés indépendamment. Deux fronts isolés espacés d'un tour de CCOUNT **plus** 10 ms peuvent être pris pour une période valide de 10 ms (un tour ≈ 53,69 s à 80 MHz). Ce n'est pas une reprise garantie sur deux fronts récents.
- [majeur] **Administration ouverte.** L'AP a une clé identique pour toutes les installations et les POST de réglage n'ont pas d'authentification applicative. Le statut affiche le régime déduit de la consigne, y compris si un front de sortie a été retardé.
- [mineur] **Validation et erreurs.** `toFloat()` suivi de `clampRatio()` transforme un texte non numérique en ratio minimal au lieu de le refuser. `handleApiWifi()` annonce une sauvegarde réussie sans vérifier le retour de `saveConfig()`.
- [mineur] **Dimensionnement conditionnel.** Un LM2596, un MP1584EN et un Mini360 ne garantissent pas la même marge pour produire 5 V après la diode à 6,5 V d'entrée. Le courant de pointe du Wemos et le ratio 9 cm par défaut de 3,50 restent à vérifier sur l'installation.
- [mineur] **Qualité de code / tests.** Aucun test du moteur ni test de compilation n'accompagne le monolithe ; les affirmations « zéro jitter » vont au-delà du code et des preuves.

## ⭐ Note globale : 3,3/10 — Montage plausible, mais sketch non compilable sur la cible testée

La sauvegarde casse explicitement la continuité temporelle, même en supposant le problème de prototype résolu.

## ⭐ Note qualité de code : 7,1/10 — Calcul lisible, validation d'intégration insuffisante

L'architecture par canal et les tampons bornés sont réutilisables ; la dépendance au prétraitement Arduino et l'absence de tests limitent la confiance.
