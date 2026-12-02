# Classement par qualité de code — analyses GPT-5.6

Ce classement reprend les notes de qualité de code des 26 rapports individuels présents dans `result_analysis_gpt5.6/`.

Le tri est effectué par note de code décroissante, puis par note globale décroissante en cas d'égalité, puis par nom de compétiteur. La note globale est affichée uniquement comme contexte : elle inclut aussi l'électronique, le comportement de panne et l'aptitude globale au projet.

| Rang | Compétiteur | Note qualité code | Note globale | Verdict code |
|---:|---|---:|---:|---|
| 1 | [claude opus 5 medium](result_analysis_gpt5.6/analyse_claude%20opus%205%20medium.md) | **9,0/10** | 8,8/10 | Invariants temps réel remarquablement maîtrisés |
| 2 | [Claude_Opus_5.5_xhigh](result_analysis_gpt5.6/analyse_Claude_Opus_5.5_xhigh.md) | **8,8/10** | 8,7/10 | Très rigoureux mais volumineux |
| 3 | [GPT-5.6_Sol_xhigh](result_analysis_gpt5.6/analyse_GPT-5.6_Sol_xhigh.md) | **8,4/10** | 8,0/10 | Meilleure modularité et testabilité du lot |
| 4 | [gpt-5.6 sol medium](result_analysis_gpt5.6/analyse_gpt-5.6%20sol%20medium.md) | **8,3/10** | 7,8/10 | Propre, défensive et maintenable |
| 5 | [Grok_4.7_medium](result_analysis_gpt5.6/analyse_Grok_4.7_medium.md) | **8,2/10** | 4,4/10 | Moteur temps réel parmi les meilleurs |
| 6 | [Gemini_4_Carbon_medium](result_analysis_gpt5.6/analyse_Gemini_4_Carbon_medium.md) | **8,1/10** | 6,9/10 | Architecture NMI rigoureuse, monolithe non testé |
| 7 | [Gemini_4_Argon_medium](result_analysis_gpt5.6/analyse_Gemini_4_Argon_medium.md) | **7,8/10** | 5,7/10 | Très structuré, avec un défaut d'état déterminant |
| 8 | [muse_wonder_1.0_medium](result_analysis_gpt5.6/analyse_muse_wonder_1.0_medium.md) | **7,7/10** | 6,6/10 | Soigné, avec plusieurs invariants manqués |
| 9 | [kimi_k3_max](result_analysis_gpt5.6/analyse_kimi_k3_max.md) | **7,1/10** | 6,1/10 | Bien structuré mais fail-safe incomplet |
| 10 | [grok 4.6 medium](result_analysis_gpt5.6/analyse_grok%204.6%20medium.md) | **7,0/10** | 5,8/10 | Compact et lisible, machine d'état incomplète |
| 11 | [kimi k3](result_analysis_gpt5.6/analyse_kimi%20k3.md) | **6,8/10** | 5,9/10 | Lisible mais trop confiant |
| 12 | [deepseek4 flash](result_analysis_gpt5.6/analyse_deepseek4%20flash.md) | **6,5/10** | 4,8/10 | Bien commenté mais trop affirmatif |
| 13 | [glm5.3](result_analysis_gpt5.6/analyse_glm5.3.md) | **6,5/10** | 2,8/10 | Architecture soignée mais non validée |
| 14 | [composer 2.5 prompt from claude](result_analysis_gpt5.6/analyse_composer%202.5%20prompt%20from%20claude.md) | **6,3/10** | 5,2/10 | Structuré mais insuffisamment déterministe |
| 15 | [claude-sonnet5-free](result_analysis_gpt5.6/analyse_claude-sonnet5-free.md) | **6,2/10** | 4,8/10 | Lisible, avec plusieurs hypothèses non vérifiées |
| 16 | [gpt-free](result_analysis_gpt5.6/analyse_gpt-free.md) | **6,2/10** | 4,6/10 | Clair mais surdimensionné |
| 17 | [gemini-free](result_analysis_gpt5.6/analyse_gemini-free.md) | **4,5/10** | 2,5/10 | Compact mais non vérifié |
| 18 | [glm_5.2_high](result_analysis_gpt5.6/analyse_glm_5.2_high.md) | **4,0/10** | 2,0/10 | Bien présenté mais non testé |
| 19 | [composer 2.5](result_analysis_gpt5.6/analyse_composer%202.5.md) | **4,0/10** | 1,2/10 | Présentation correcte, validation technique insuffisante |
| 20 | [gemini 3.1 pro](result_analysis_gpt5.6/analyse_gemini%203.1%20pro.md) | **3,8/10** | 2,3/10 | Intention lisible, robustesse faible |
| 21 | [qwen3.6_prompt_from_claude](result_analysis_gpt5.6/analyse_qwen3.6_prompt_from_claude.md) | **3,5/10** | 1,0/10 | Ambitieux mais non intégré |
| 22 | [Swift_1.5_Qwen3.8-27B_medium-IQ3S](result_analysis_gpt5.6/analyse_Swift_1.5_Qwen3.8-27B_medium-IQ3S.md) | **2,5/10** | 0,6/10 | Structure apparente, fondations incorrectes |
| 23 | [qwen3.6](result_analysis_gpt5.6/analyse_qwen3.6.md) | **2,5/10** | 0,5/10 | Long et explicatif, mais techniquement non viable |
| 24 | [qwen3.6-35b-fp8-freetoken](result_analysis_gpt5.6/analyse_qwen3.6-35b-fp8-freetoken.md) | **2,0/10** | 0,3/10 | Très volumineux pour une logique non viable |
| 25 | [gemma4](result_analysis_gpt5.6/analyse_gemma4.md) | **1,2/10** | 0,2/10 | Code incomplet et incohérent |
| 26 | [qwen35](result_analysis_gpt5.6/analyse_qwen35.md) | **1,0/10** | 0,1/10 | Artefact généré incohérent |

## Lecture rapide

- **Meilleure qualité de code** : `claude opus 5 medium` — machine d'état et invariants NMI les plus rigoureux.
- **Meilleure modularité et testabilité** : `GPT-5.6_Sol_xhigh` — calculs extraits et tests natifs, malgré une couverture encore partielle.
- **Plus grand écart code/global** : `Grok_4.7_medium` — excellent moteur temps réel, mais alimentation non fonctionnelle.
- **Nouveau compétiteur** : `Gemini_4_Carbon_medium` entre directement 6e grâce à son NMI, son seqlock et sa reprise correcte; son monolithe et l'absence de tests limitent sa note de code.
