# Competitor Code Ranking Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add `Gemini_4_Carbon_medium` to the GPT-5.6 benchmark and publish a root-level code-quality ranking linked from the README.

**Architecture:** The individual analysis remains the source of truth for Carbon’s scores and findings. The French recap, English recap, and root ranking repeat those exact values; the root ranking links every competitor to its individual report.

**Tech Stack:** Markdown, ESP8266/Arduino static review, Git validation, Cursor Markdown diagnostics.

## Global Constraints

- Analyze Carbon directly from all three files in `competitors/Gemini_4_Carbon_medium/`.
- Keep every model and reasoning-level variant as a separate competitor.
- Do not delegate analysis to a subagent.
- Sort the root ranking by code score descending, then overall score descending, then competitor name.
- Use relative links from the repository root.

---

### Task 1: Analyze Gemini 4 Carbon

**Files:**
- Read: `competitors/Gemini_4_Carbon_medium/deye_fan.ino`
- Read: `competitors/Gemini_4_Carbon_medium/SCHEMA_ELECTRONIQUE.md`
- Read: `competitors/Gemini_4_Carbon_medium/schema_complet.svg`
- Create: `result_analysis_gpt5.6/analyse_Gemini_4_Carbon_medium.md`

**Interfaces:**
- Consumes: the benchmark criteria from `prompt_analysis.md` and the established report format.
- Produces: one overall score, one code-quality score, technical findings, and short verdicts used by later tasks.

- [ ] Read all three Carbon deliverables.
- [ ] Trace timer units, first-edge handling, stall/restart state, 2 PPR mathematics, ISR/IRAM safety, persistence, Web security, and electrical viability.
- [ ] Write the complete French report with severity-tagged defects and concrete impacts.
- [ ] Re-read each decisive claim against the source before freezing both scores.

### Task 2: Update Both Global Recaps

**Files:**
- Modify: `result_analysis_gpt5.6/recapitulatif_global_gpt5.6.md`
- Modify: `result_analysis_gpt5.6/recapitulatif_global_gpt5.6_en.md`

**Interfaces:**
- Consumes: Carbon’s exact scores and verdicts from Task 1 plus the 25 existing reports.
- Produces: synchronized 26-competitor French and English rankings.

- [ ] Change inventory totals from 25 to 26.
- [ ] Insert Carbon in the overall table at the position dictated by its overall score.
- [ ] Insert Carbon in both overall and code-quality rankings with correct renumbering.
- [ ] Add Carbon to architecture comparisons only where its method materially differs.
- [ ] Translate Carbon’s summary fully into English rather than reusing French text.

### Task 3: Publish the Root Code-Quality Ranking

**Files:**
- Create: `classement_qualite_code_gpt5.6.md`
- Modify: `README.md`

**Interfaces:**
- Consumes: all 26 report scores and code verdicts.
- Produces: a navigable root ranking and one README entry point.

- [ ] Create a 26-row Markdown table containing rank, linked competitor name, code score, overall score, and short code verdict.
- [ ] Apply tie-breaking in this order: code score, overall score, competitor name.
- [ ] Add a visible relative link to `classement_qualite_code_gpt5.6.md` in the README Results section.

### Task 4: Verify Consistency

**Files:**
- Verify: `result_analysis_gpt5.6/analyse_*.md`
- Verify: `result_analysis_gpt5.6/recapitulatif_global_gpt5.6.md`
- Verify: `result_analysis_gpt5.6/recapitulatif_global_gpt5.6_en.md`
- Verify: `classement_qualite_code_gpt5.6.md`
- Verify: `README.md`

**Interfaces:**
- Consumes: all generated documentation.
- Produces: evidence that coverage, scores, links, and Markdown are consistent.

- [ ] Confirm 26 competitor folders and 26 individual reports.
- [ ] Confirm 26 table entries in each recap and the root ranking.
- [ ] Confirm Carbon’s two scores match in all four locations.
- [ ] Search for stale “25 competitors” wording and placeholders.
- [ ] Run `git diff --check`.
- [ ] Read Markdown diagnostics for every edited file and fix introduced issues.
