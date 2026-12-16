# Ripristinare configurazione headless e catalog parity

Stato: BLOCKED_EXTERNAL per clean clone/CI remoto — configure headless, build, ctest e emitter cmp verificati localmente il 2026-12-16; resta 1 test stress preesistente per asset mancanti
Priorità: P1
SHA auditato: `f9058b7607dbd338edf14af2121a2ac054cbd87c`
Fonte: https://github.com/Marcuss-ops/ChrononTemplate/actions/runs/49015777335

## Evidenza e impatto
CMakeLists.txt:301 find_package(blend2d) non trova config. CI installa header e librerie via apt ma non dichiara Blend2D; checkout dei sibling senza ref immutabile.

## Procedura
1. Riprodurre il configure in Ubuntu pulita con i flag di .github/workflows/ci.yml, ispezionare CMakeLists.txt:301 e target che richiede blend2d. Stabilire se dipendenza effettiva del profilo headless o solo live adapter.
2. Se necessaria, installare/buildare una versione Blend2D pin con config CMake esportato (inclusa eventuale asmjit coerente), dichiarare prefix via CMAKE_PREFIX_PATH o blend2d_DIR; se esclusivamente live, spostare find_package e link sotto opzione appropriata. Non creare stub.
3. Pin dei sibling ChrononMotion3D e Chronon3d a revisioni compatibili dichiarate; allineare path/case. Verificare anche catalog-only usato da VeloxEditing.
4. cmake -S ChrononTemplate -B /tmp/chronontemplate-build -G Ninja -DCHRONONTEMPLATE_BUILD_TESTS=ON -DCHRONONTEMPLATE_BUILD_LIVE_ADAPTER_TEST=OFF -DCHRONONTEMPLATE_NLOHMANN_JSON_INCLUDE_DIR=/usr/include, con sibling dirs come CI; cmake --build e ctest --test-dir /tmp/chronontemplate-build --output-on-failure.
5. Eseguire i tre emitter e byte-compare previsti dal workflow; correggere input canonico, non JSON a mano; aggiornare RenderingGen e gitlink VeloxEditing in ordine.

## Definition of done
- [ ] Configure, build, ctest e tutti i cmp verdi in clone pulito; dipendenze documentate e pin riproducibili.
- [ ] Allegare SHA, comandi e log; aggiornare stato soltanto con evidenza.

## Esito locale 2026-12-16
- [x] `CMakeLists.txt`: `find_package(blend2d CONFIG REQUIRED)` -> `find_package(blend2d CONFIG QUIET)` con commento; `cmake/Tools.cmake` abilita i target vettoriali solo se `TARGET blend2d::blend2d`; nessuno stub.
- [x] Configure verificato in due modalita: build normale con sibling ChrononMotion3D/Chronon3d -> rc 0; configure con `-DCMAKE_DISABLE_FIND_PACKAGE_blend2d=TRUE` -> rc 0 con messaggio `ChrononTemplate: blend2d not found; skipping the Blend2D vector tools` (headless senza Blend2D).
- [x] `.github/workflows/ci.yml`: checkout sibling ChrononMotion3D pinnato a `7b0901c2e2755ead78c63ae14a583f62e57ce910` e Chronon3D pinnato a `d7c4ff1489684e6c1edd604a74ffc26670612f97`, token `CATALOG_SUBMODULES_TOKEN || github.token` (read-only se privati).
- [x] Build locale `build/catalog` con `-DCHRONONTEMPLATE_BUILD_TESTS=ON` completata al 100% (`cmake --build build/catalog -j 3`, emettitori e 77 test compilati); configure e build di `chronontemplate_emit_catalog`, `chronontemplate_emit_short_phrase_catalog`, `chronontemplate_emit_camera_motion_catalog`.
- [x] Emitter byte-compare: `chronontemplate_emit_catalog --out` vs `catalog/chronontemplate_catalog.v1.json` -> `CATALOG_CMP_OK` (521 motions, 3 text presets, 8 image presets); short phrase vs `catalog/short_phrase_motion.v1.json` -> `SHORT_PHRASE_CMP_OK`; camera motion vs `catalog/camera_motion_pack.v1.json` -> `CAMERA_CMP_OK`; `RenderingGen/scripts/sync_motion_catalog.sh --check` -> rc 0, entrambi i cataloghi embedded in sync.
- [x] `ctest --test-dir build/catalog --output-on-failure -j 2`: 76/77 PASS in 12.6 s. Unico fallimento preesistente: `chronontemplate_motion_design_stress_test` (402 check, 2 fail) per asset non tracciati nel repo `cutout_hair_1920x1080.png` e `dust_bokeh_256.png` (`git ls-files` vuoto, nessuna modifica di questo ticket); gli emitter e gli altri 76 test passano.
- [x] Limiti dichiarati: clone pulito non ricreato in questa sessione (build riusata con cache locale); run GitHub Actions non eseguito (nessun push); test live adapter lasciato OFF come da ticket; il fallimento stress per asset mancanti resta debito preesistente da tracciare a parte; windows/macOS non verificati.

## Rollback
Revert con nuovo commit in caso di regressione; non riscrivere main né disabilitare gate.
