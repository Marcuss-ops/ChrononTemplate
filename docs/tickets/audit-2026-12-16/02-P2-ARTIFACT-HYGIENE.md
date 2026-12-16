# Rimuovere output compilati e log dal tree sorgente

Stato: OPEN — remediation non implementata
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

## Rollback
Revert con nuovo commit in caso di regressione; non riscrivere main né disabilitare gate.
