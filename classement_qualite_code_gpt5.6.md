# Classement par qualité de code — analyses GPT-5.6

Ce classement reprend les notes de qualité de code des 42 rapports individuels présents dans `result_analysis_gpt5.6/`. Chaque niveau de raisonnement a sa propre ligne : `kimi k3` correspond à high et `kimi_k3_max` à max.

Le tri est effectué par note de code décroissante, puis par note globale décroissante en cas d'égalité, puis par nom de compétiteur. La note globale est affichée uniquement comme contexte : elle inclut aussi l'électronique, le comportement de panne et l'aptitude globale au projet.

| Rang | Compétiteur | Note qualité code | Note globale | Verdict code |
|---:|---|---:|---:|---|
| 1 | [gpt6.1sol_medium](result_analysis_gpt5.6/analyse_gpt6.1sol_medium.md) | **9,2/10** | 8,5/10 | Meilleur code validé et défensif sur ESP8266 |
| 2 | [gpt6.2_sol_medium](result_analysis_gpt5.6/analyse_gpt6.2_sol_medium.md) | **9,1/10** | 8,4/10 | Moteur indépendant des GPIO, tests exécutables et échec de sauvegarde traité avant application. |
| 3 | [claude opus 5 medium](result_analysis_gpt5.6/analyse_claude%20opus%205%20medium.md) | **9,0/10** | 8,8/10 | Invariants temps réel remarquablement maîtrisés |
| 4 | [gpt6.2_astra_medium](result_analysis_gpt5.6/analyse_gpt6.2_astra_medium.md) | **8,9/10** | 8,2/10 | Partition FPGA/firmware rigoureuse et HDL précis |
| 5 | [Claude_Opus_5.5_xhigh](result_analysis_gpt5.6/analyse_Claude_Opus_5.5_xhigh.md) | **8,8/10** | 8,7/10 | Très rigoureux mais volumineux |
| 6 | [GPT-5.6_Sol_xhigh](result_analysis_gpt5.6/analyse_GPT-5.6_Sol_xhigh.md) | **8,4/10** | 8,0/10 | Excellente modularité et testabilité |
| 7 | [gpt-5.6 sol medium](result_analysis_gpt5.6/analyse_gpt-5.6%20sol%20medium.md) | **8,3/10** | 7,8/10 | Propre, défensive et maintenable |
| 8 | [Grok_4.7_medium](result_analysis_gpt5.6/analyse_Grok_4.7_medium.md) | **8,2/10** | 4,4/10 | Moteur temps réel parmi les meilleurs |
| 9 | [Gemini_4_Carbon_medium](result_analysis_gpt5.6/analyse_Gemini_4_Carbon_medium.md) | **8,1/10** | 6,9/10 | Architecture NMI rigoureuse, monolithe non testé |
| 10 | [Gemini_4_Argon_medium](result_analysis_gpt5.6/analyse_Gemini_4_Argon_medium.md) | **7,8/10** | 5,7/10 | Très structuré, avec un défaut d'état déterminant |
| 11 | [gemini_4_neon_high](result_analysis_gpt5.6/analyse_gemini_4_neon_high.md) | **7,8/10** | 4,2/10 | État de reprise explicite, publication ISR/NMI non garantie. |
| 12 | [muse_wonder_1.0_medium](result_analysis_gpt5.6/analyse_muse_wonder_1.0_medium.md) | **7,7/10** | 6,6/10 | Soigné, avec plusieurs invariants manqués |
| 13 | [gemini_4_neon_xhigh](result_analysis_gpt5.6/analyse_gemini_4_neon_xhigh.md) | **7,3/10** | 2,4/10 | Bonne séparation de l'état NMI, défaut de fraîcheur et intégration non testée. |
| 14 | [strata-qwen3.8-flash-next-iq3-s_medium](result_analysis_gpt5.6/analyse_strata-qwen3.8-flash-next-iq3-s_medium.md) | **7,2/10** | 4,0/10 | Bonne structure fixe, invariants de sûreté manqués |
| 15 | [kimi_k3_max](result_analysis_gpt5.6/analyse_kimi_k3_max.md) | **7,1/10** | 6,1/10 | Bien structuré mais fail-safe incomplet |
| 16 | [gemini_4_neon_medium](result_analysis_gpt5.6/analyse_gemini_4_neon_medium.md) | **7,1/10** | 3,3/10 | Moteur factorisé, type de retour incompatible avec les prototypes générés. |
| 17 | [grok 4.6 medium](result_analysis_gpt5.6/analyse_grok%204.6%20medium.md) | **7,0/10** | 5,8/10 | Compact et lisible, machine d'état incomplète |
| 18 | [strata-qwen3.8-flash-next-iq3-s_medium-cline](result_analysis_gpt5.6/analyse_strata-qwen3.8-flash-next-iq3-s_medium-cline.md) | **7,0/10** | 2,1/10 | Structuré mais techniquement sous-validé |
| 19 | [kimi k3](result_analysis_gpt5.6/analyse_kimi%20k3.md) | **6,8/10** | 5,9/10 | Lisible mais trop confiant |
| 20 | [qwen4-35b-a3b-basalt_high](result_analysis_gpt5.6/analyse_qwen4-35b-a3b-basalt_high.md) | **6,7/10** | 5,4/10 | Cohérent mais peu validé et mesure lente |
| 21 | [deepseek4 flash](result_analysis_gpt5.6/analyse_deepseek4%20flash.md) | **6,5/10** | 4,8/10 | Bien commenté mais trop affirmatif |
| 22 | [glm5.3](result_analysis_gpt5.6/analyse_glm5.3.md) | **6,5/10** | 2,8/10 | Architecture soignée mais non validée |
| 23 | [strata_qwen3.8_flash_next_3pass-medium](result_analysis_gpt5.6/analyse_strata_qwen3.8_flash_next_3pass-medium.md) | **6,4/10** | 2,7/10 | Décomposition correcte, timeout dangereux |
| 24 | [composer 2.5 prompt from claude](result_analysis_gpt5.6/analyse_composer%202.5%20prompt%20from%20claude.md) | **6,3/10** | 5,2/10 | Structuré mais insuffisamment déterministe |
| 25 | [claude-sonnet5-free](result_analysis_gpt5.6/analyse_claude-sonnet5-free.md) | **6,2/10** | 4,8/10 | Lisible, avec plusieurs hypothèses non vérifiées |
| 26 | [gpt-free](result_analysis_gpt5.6/analyse_gpt-free.md) | **6,2/10** | 4,6/10 | Clair mais surdimensionné |
| 27 | [qwen4-35b-a3b-ud-iq4_xs_high_q4](result_analysis_gpt5.6/analyse_qwen4-35b-a3b-ud-iq4_xs_high_q4.md) | **5,9/10** | 0,8/10 | Organisé mais masques GPIO fatalement tronqués |
| 28 | [openfox_strata_qwen3.8-flash-next-iq3_s_medium](result_analysis_gpt5.6/analyse_openfox_strata_qwen3.8-flash-next-iq3_s_medium.md) | **5,8/10** | 1,5/10 | Présentation riche autour d'API incompatibles |
| 29 | [qwen4-35b-a3b-ud-iq4_xs_high](result_analysis_gpt5.6/analyse_qwen4-35b-a3b-ud-iq4_xs_high.md) | **5,5/10** | 1,6/10 | Lisible mais architecture incapable de répondre au besoin |
| 30 | [strata_qwen3.8_flash_next_2pass-medium](result_analysis_gpt5.6/analyse_strata_qwen3.8_flash_next_2pass-medium.md) | **5,0/10** | 0,5/10 | Ambitieux mais insuffisamment vérifié |
| 31 | [gemini-free](result_analysis_gpt5.6/analyse_gemini-free.md) | **4,5/10** | 2,5/10 | Compact mais non vérifié |
| 32 | [glm_5.2_high](result_analysis_gpt5.6/analyse_glm_5.2_high.md) | **4,0/10** | 2,0/10 | Bien présenté mais non testé |
| 33 | [composer 2.5](result_analysis_gpt5.6/analyse_composer%202.5.md) | **4,0/10** | 1,2/10 | Présentation correcte, validation technique insuffisante |
| 34 | [gemini 3.1 pro](result_analysis_gpt5.6/analyse_gemini%203.1%20pro.md) | **3,8/10** | 2,3/10 | Intention lisible, robustesse faible |
| 35 | [qwen3.6_prompt_from_claude](result_analysis_gpt5.6/analyse_qwen3.6_prompt_from_claude.md) | **3,5/10** | 1,0/10 | Ambitieux mais non intégré |
| 36 | [strata_inkling2_mini_sq10](result_analysis_gpt5.6/analyse_strata_inkling2_mini_sq10.md) | **2,8/10** | 0,2/10 | Code incomplet sur des hypothèses temporelles invalides |
| 37 | [Swift_1.5_Qwen3.8-27B_medium-IQ3S](result_analysis_gpt5.6/analyse_Swift_1.5_Qwen3.8-27B_medium-IQ3S.md) | **2,5/10** | 0,6/10 | Structure apparente, fondations incorrectes |
| 38 | [qwen3.6](result_analysis_gpt5.6/analyse_qwen3.6.md) | **2,5/10** | 0,5/10 | Long et explicatif, mais techniquement non viable |
| 39 | [bonsai_2.5](result_analysis_gpt5.6/analyse_bonsai_2.5.md) | **2,5/10** | 0,1/10 | Code ESP32 superficiellement complet pour la mauvaise cible |
| 40 | [qwen3.6-35b-fp8-freetoken](result_analysis_gpt5.6/analyse_qwen3.6-35b-fp8-freetoken.md) | **2,0/10** | 0,3/10 | Très volumineux pour une logique non viable |
| 41 | [gemma4](result_analysis_gpt5.6/analyse_gemma4.md) | **1,2/10** | 0,2/10 | Code incomplet et incohérent |
| 42 | [qwen35](result_analysis_gpt5.6/analyse_qwen35.md) | **1,0/10** | 0,1/10 | Artefact généré incohérent |

## Lecture rapide

- **Meilleure qualité de code** : `gpt6.1sol_medium` — compilation ESP8266 reproductible, contrôles défensifs et preuves ELF/IRAM.
- **Meilleure architecture à contrainte temporelle stricte** : `gpt6.2_astra_medium` — le FPGA isole effectivement la génération tach du WiFi, au prix d'un matériel additionnel important.
- **Meilleure machine d'état NMI logicielle** : `claude opus 5 medium` — amorçage, invalidation et reprise après panne les plus rigoureux.
- **Meilleure entrée du nouveau lot** : `gpt6.2_sol_medium`, deuxième en code (9,1/10) et quatrième au global (8,4/10). Ses tests de reprise passent ; une écriture flash peut néanmoins retarder les IRQ.
- **Plus grand écart code/global** : `qwen4-35b-a3b-ud-iq4_xs_high_q4` — 5,9 en code contre 0,8 au global : les masques GPIO tronqués empêchent toute sortie.
- **Point d'attention** : plusieurs nouveaux concurrents présentent un code bien structuré mais des défauts fonctionnels bloquants; la qualité de présentation ne remplace ni la compilation cible ni la validation temporelle.
