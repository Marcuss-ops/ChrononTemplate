# Rimuovere output compilati e log dal tree sorgente

Stato: CLOSED_LOCAL — pulizia artefatti e guard CI verificati localmente il 2026-12-16; run GitHub Actions non eseguito
Priorità: P2
SHA auditato: `f9058b7607dbd338edf14af2121a2ac054cbd87c`
Fonte: https://github.com/Marcuss-ops/ChrononTemplate/commit/f9058b7607dbd338edf14af2121a2ac054cbd87c

## Evidenza e impatto
Albero main include 12+ file .obj e build_final_suite.log, build_offsets.log, build_stress_scale.log, build_suite_fixes.log in root; possibile debito già coperto da docs/tickets/TICKET-REPO-ARTIFACTS-HYGIENE-2026-11-22.md. Verificare se OBJ siano asset 3D intenzionali prima di eliminare.

## Procedura
1. Con git ls-files e file/size distinguere Wavefront OBJ sorgente (da mantenere e spostare in assets se appropriato) da oggetti compilati o output di showcase; controllare referenze CMake/catalog/test.
2. Leggere ticket hygiene esistente, determinare se ogni log è evidenza necessaria; archiviare evidenze essenziali in artifact CI con checksum o directory documentata, non cancellare fixture/golden.
3. Aggiornare .gitignore per build tree/log generati con pattern stretti; git rm --cached solo file confermati generati. Non riscrivere history.
4. Clean build, ctest ed emitter; git status --porcelain deve restare pulito. Aggiungere guard sul tree per output generati con allowlist motivata.

## Definition of done
- [ ] Nessun output generato non autorizzato nel tree; asset legittimi preservati e build riproducibile.
- [ ] Allegare SHA, comandi e log; aggiornare stato soltanto con evidenza.

## Esito locale 2026-12-16
- [x] Verifica tipo file: i 13 `.obj` in root non sono Wavefront OBJ sorgente ma oggetti compilati COFF; rimossi dal tree e dall'indice con `git rm` (nomi: `01_subject_floating_push.obj`, `02_portrait_parallax_drift.obj`, `03_historical_archive_framing.obj`, `04_cinematic_title_beat.obj`, `06_documentary_still_evidence.obj`, `07_archive_scene_pan.obj`, `08_tactical_radar_graphic.obj`, `13_newspaper_headline_wipe.obj`, `16_evidence_callout_card.obj`, `17_classified_nightvision_reticle.obj`, `18_witness_portrait_focus.obj`, `19_chapter_title_card.obj`, `20_climax_multilayer_parallax.obj`).
- [x] Rimossi con `git rm` 13 file `.log` generati: 4 root (`build_final_suite.log`, `build_offsets.log`, `build_stress_scale.log`, `build_suite_fixes.log`) e 9 in `catalog/maps/samples/` (`city_dive_build.log`, `nasa_blue_marble_august.log`, `nasa_blue_marble_august_gpu.log`, `natural_earth_hypso_relief_water.log`, `natural_earth_hypso_relief_water_gpu.log`, `natural_earth_landcover_relief_water.log`, `natural_earth_landcover_relief_water_gpu.log`, `white_claude_map.log`, `white_claude_map_gpu.log`). Totale 26 file rimossi; nessun asset/fixture/golden toccato.
- [x] `.gitignore`: pattern stretti `/*.obj`, `/build_*.log`, `/catalog/maps/samples/*.log`.
- [x] `.github/workflows/ci.yml`: step `Artifact hygiene guard` che fallisce se `git -C ChrononTemplate ls-files '*.obj' '*.log'` restituisce file o se `git -C ChrononTemplate status --porcelain` e sporco dopo build/emitters.
- [x] Verifiche locali post-rimozione: `git ls-files '*.obj' '*.log'` vuoto; configure headless, build 100% e emitter `cmp` tutti verdi; ctest 76/77 (unico fail preesistente `chronontemplate_motion_design_stress_test` per asset PNG mancanti non tracciati); nessun nuovo file tracciato/untracked nel tree dopo build.
- [x] Limiti dichiarati: run GitHub Actions non eseguito; il guard richiede albero pulito sul runner (dopo commit) e non e stato eseguito li; nessuna riscrittura history; verifica su clone pulito rimandata a CI.

## Rollback
Revert con nuovo commit in caso di regressione; non riscrivere main né disabilitare gate.
