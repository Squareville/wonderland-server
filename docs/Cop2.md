# COP2 integration

The local feature/cop2 branch starts at Aaron's experimental 4d2c9071. It has a
separate client, server, player database and artifact directory. Keep upstream
read-only and commits local for manual publication.

## Ownership

Christopher, 19 December 2026

> The original ugc lxfml's in the server should remain untouched and vanilla

> No client mods yet.

> we are keeping hkx *strictly* out of cop2 and DLU.

The client supplies temporary geometry and all collision. The server owns saves,
permissions, scheduling, resource budgets, manifests, storage and dashboard presets.
COP2 is the sole visual processor. It builds optimized NIFs and DDS icons from copies
of saved source and renders car and rocket icons from native assemblyPartLOTs.
Keep server defaults, type presets and individual overrides in that order.

## Delivery and checks

0. Isolate the baseline and check dependencies and build portability.
1. Replace processing with a bounded external COP2 process.
2. Compare rocket and car results with known renders.
3. Verify Brick-by-Brick output and original source preservation.
4. Exercise SD0 downloads and native manifest packets for placed models.
5. Validate visible mesh, local collision and cache reuse with a cold visitor,
   re-entry and full restart. HTTP success alone cannot prove this.
6. Test saves, superseded jobs, deletion and live updates.
7. Test budgets, failure recovery, dashboard previews and preset changes.
8. Run Windows and Linux tests and record performance and deployment details.
9. Review dependencies, migrations, docs and local commits for integration.
