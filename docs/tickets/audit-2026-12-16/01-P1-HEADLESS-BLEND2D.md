# Ripristinare configurazione headless e catalog parity

Stato: OPEN — remediation non implementata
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

## Rollback
Revert con nuovo commit in caso di regressione; non riscrivere main né disabilitare gate.
