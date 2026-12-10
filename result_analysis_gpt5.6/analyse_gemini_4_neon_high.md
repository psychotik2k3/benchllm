# Analyse — gemini_4_neon_high

**Sources analysées** : [deye_fan.ino](../competitors/gemini_4_neon_high/deye_fan.ino), [schema_electronique.md](../competitors/gemini_4_neon_high/schema_electronique.md).

**Niveau de preuve** : revue du firmware et du câblage. La première tentative de compilation a échoué dans les en-têtes de la chaîne Windows (`bits/c++config.h`), avant de diagnostiquer le sketch. Le second essai n'a pas été exécuté pour cette variante. **Compilation indéterminée**, ni réussite ni échec attribué au compétiteur. Aucun essai sur carte.

## ✅ Points techniques positifs

### Temps réel / ISR et génération
Capture sur front descendant et horodatage CCOUNT ; un multiplicateur et un décalage sont empaquetés dans un mot de 32 bits pour appliquer le ratio dans l'ISR. Le produit est borné : à 160 MHz et 300 ms, `(48 000 000 >> 9) × 32 767` reste inférieur à 2³². En sortie, Timer1 NMI sert deux échéances indépendantes, avance chacune par addition de demi-période et recale une échéance déjà dépassée. Pas de calcul flottant dans ce chemin.

### Démarrage, filtrage, protocole et perte de signal
`loadConfig()` précède `initRealTimeEngine()`, qui précède le WiFi. Aucun signal n'est inventé au boot. Deux périodes de 3 à 300 ms sont nécessaires à l'activation, soit trois fronts ; moyenne de deux périodes consécutives pour atténuer l'asymétrie des deux pôles, puis IIR 1/4. Les fronts trop proches ne déplacent pas la référence. À l'arrêt, la NMI libère la sortie et incrémente `timeoutCount` : le prochain front fait réamorcer la capture au lieu de réutiliser l'ancienne période. Seuil de 800 ms, vérifié au plus toutes les 10 ms en fonctionnement nominal.

### Réseau, interface, mémoire et persistance
AP maintenu pendant les tentatives STA, fenêtre de connexion de 20 s suivie d'une pause. Le tableau de bord en flash présente RPM, Hz, disponibilité des voies et LED ; il ne remplace pas les saisies à chaque sondage. JSON échappé et borné. `offsetof(PersistentConfig, crc32)` exclut explicitement le CRC ; les ratios rechargés doivent être finis et dans la plage.

### Documentation hardware
Le texte décrit correctement les moteurs sur leurs rails respectifs, un seul tach par paire, les rappels à 3,3 V et les sorties NPN à collecteur ouvert. Il demande de contrôler la référence de masse et prévoit un cavalier pour l'USB. Ces principes ne lèvent pas l'erreur du dessin ci-dessous.

### Qualité de code générale (positif)
Un seul traitement d'entrée pour les deux voies, unités identifiables, séparation des champs écrits par la capture et par la NMI. Le compteur de timeout rend explicite le passage de l'état « arrêté » à une nouvelle acquisition. Les fonctions de réseau et de présentation restent hors du moteur.

## ❌ Points techniques négatifs

- [critique] **Le schéma détaillé d'alimentation contredit le texte.** Dans le « Bloc 1 », un `+` part de `+Vfan_9cm` **avant D1** ; le trait vertical descend au `+` de la ligne `DEYE GND`. Suivre ce dessin littéralement court-circuite le rail 9 cm à la masse. Ce n'est pas un défaut intrinsèque du OU à Schottky décrit dans le texte, mais le plan livré ne peut pas servir de référence de câblage.
- [majeur] **La marge d'alimentation annoncée n'est pas démontrée.** Le « total max » 0,21 A utilise ~0,045 A **moyen** pour l'électronique. Avec les valeurs de pointe du document, 0,16 + 0,13 ≈ 0,29 A avant prise en compte de la durée et des condensateurs. Le courant inscrit sur l'ancien moteur n'est pas la spécification de protection du connecteur. La tenue de 5 V à partir de 6 V avant Schottky dépend aussi du buck réel.
- [majeur] **Isolation de la capture non garantie.** L'entrée reste une IRQ GPIO masquable : un horodatage précis à l'entrée de l'ISR ne date pas matériellement le front. Le NMI ne corrige pas une capture retardée pendant le WiFi ou un commit. La sortie autorise en outre un basculement jusqu'à 4 µs en avance et un réarmement minimal de 10 µs.
- [majeur] **Publication multi-champs.** `pulseSeq` est incrémenté à la fin, sans état « écriture en cours ». Si une publication précédente n'a pas encore été consommée, la NMI peut voir ce numéro en attente pendant que l'ISR prépare le jeu suivant : `targetOutHalfCycles` et `lastPulseCycles` ne sont pas un snapshot garanti. La barrière compilateur n'empêche pas la préemption.
- [majeur] **Contrôles Web ouverts.** Pas d'authentification HTTP sur les ratios, le WiFi ni la remise usine. Les valeurs sont modifiées en RAM avant confirmation de l'EEPROM ; la reconfiguration WiFi se poursuit même après une erreur de sauvegarde.
- [mineur] **Qualité de code / tests.** Le monolithe mêle le moteur, le HTML et les appels SDK ; pas de test livré. Le retour `ChannelTelemetry` défini tardivement mérite un contrôle du prétraitement Arduino, **pas** une déclaration d'échec par analogie avec medium. La lecture directe de `0x3FF00014` et les seuils calculés sur `F_CPU` demandent un essai à chaque fréquence annoncée.

## ⭐ Note globale : 4,2/10 — Bonne reprise tach, dessin d'alimentation à ne pas câbler tel quel

La pénalité décisive vient du chemin rail–masse représenté, pas d'un échec de compilation supposé. C'est la meilleure logique de qualification et d'expiration des trois Neon face aux périodes rejetées.

## ⭐ Note qualité de code : 7,8/10 — Machine d'état explicite, preuve de cohérence incomplète

Les limites arithmétiques et la reprise sont mieux traitées que dans medium. La publication concurrente, les contrôles HTTP et l'absence de tests l'empêchent de rejoindre les meilleures notes de code.
