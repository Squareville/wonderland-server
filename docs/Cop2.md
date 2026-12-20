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

## Reproduce the integration

Use an isolated deployment and an empty SQLite player database. The server branch starts
at 4d2c9071. Pair it with COP2 947d5d2 or a compatible later tracing build. No worker
source is vendored into the server. Keep the worker, the effective client, generated files
and runtime data outside Git. Never copy an existing server's credentials into the lab.

1. Configure the server as usual with ENABLE_TESTING=ON. Build MasterServer, AuthServer,
   ChatServer, WorldServer, UgcServer, DashboardServer, dUgcTests, dDatabaseSqliteTests
   and dGameTests. Deploy their runtime dependencies and migrations. If using the dashboard,
   include its updated static assets and templates. Install COP2 beside UgcServer.
2. Use a separate copy of the unpacked client with project data overlaid. Set
   `client_location` to this directory, `database_type=sqlite` and a private
   `sqlite_database_path`. Keep TCP and UDP services on loopback for local testing.
   Use distinct ports for the master links, chat sockets, UGC service and world range.
   The stock client uses UDP port 1001 for login and ignores AUTHSERVERPORT. If another
   server already uses 127.0.0.1 on ports 1001 and 1002, first check that 127.0.0.2 is
   available on both ports. In the isolated authconfig.ini set auth_server_port=1001 and
   bind_ip=127.0.0.2. This overrides sharedconfig.ini for auth alone. Set the lab client's
   boot.cfg entry to AUTHSERVERIP=0:127.0.0.2, and fully restart the client. Keep the
   original world and UGC loopback addresses. Verify the socket owners on both addresses
   before login. Contacting a different server can produce a game version error.
3. Use fresh configuration defaults. Run `MasterServer --migrations-only` and verify the
   result before creating disposable accounts. Old databases may run unrelated historical
   migrations including brick normalization. Back up and rehearse any migration separately.
4. Run the tests below. Enable `enable_ugc_server=1` on master, then `ugc_manifest=1`
   and `ugc_manifest_models=1` in sharedconfig.ini. The test client's boot.cfg must target
   the isolated auth socket and UGC HTTP endpoint. Use `UGCUSE3DSERVICES=7:0,` and
   `UGCSERVERDIR=0:/ugc,` with matching address and port. Preserve every trailing comma.
5. Start master from its own binary directory. Confirm both startup worlds are ready,
   check the listening interfaces and request the UGC server's `/status`. The dashboard
   is optional. Keep it local and use its authenticated routes for administration.
6. To stop serving generated files, turn off both manifest switches, restart the worlds
   and disable the separate service. Keep source rows and working backups. A stored
   derivative is disposable. Changing a worker or client library requires a deliberate
   reprocess of existing results.

### Automated acceptance

Run the first three commands in the build directory. Run the last one from the configured
runtime directory with the paths adjusted to your checkout and private client.

```text
dUgcTests
dDatabaseSqliteTests
dGameTests --gtest_filter=*Ugc*:*UGC*:*BrickByBrick*:*Modular*
python <checkout>/tests/dUgcTests/cop2_smoke.py <client>/res/BrickModels/3littlebricks.lxfml
```

On Linux use the executable paths with ./ and quote the test filter. The smoke test
checks raw XML and SD0 equivalence, rocket and car assembly, a valid DDS, a PNG, three
LODs, pre-bake output, checksums and rejection of malformed input. It uses temporary files.

### Gameplay acceptance

Start with a fresh visitor cache and an approved test property. Record the blueprint ID
of a served model and inspect the model after the client settles. Verify the baked appearance,
walk into the model and check that picking it up and editing it as the owner still works.
For a new save, watch the temporary model while the job runs and check the switch after
publication. Re-enter as the visitor and repeat after a full client restart.

```text
python check_client_cache.py <client> <ugc_output_dir> <blueprint> --log <ugc_log> > first.json
python check_client_cache.py <client> <ugc_output_dir> <blueprint> --log <ugc_log> --previous first.json
```

The checker lives in tests/dUgcTests. Exit 1 means the cached NIF differs or collision data
is absent. Exit 2 means the current files match but changed between observations. Use the same UGC log
across both visits and isolate other clients. The optional --log flag counts logged NIF
requests and HTTP 200 responses. A null new_downloads means the snapshots cannot be compared.
A positive response delta shows another transfer even when the files are unchanged. Wait
for log buffers to flush before interpreting zero and verify logging during the first visit.
A collision file does not prove collision works. Never replace a player's cache during this test.

## Evidence and limits

Local validation on 19 December 2026 used MSVC on Windows and Clang for the server on Linux,
with separate Windows and Linux COP2 builds. Aaron's baseline UGC suite required relinking
against an available Embree build on Linux. 68 tests passed and two optional integrations
were skipped. The original Windows baseline required portability changes.

* Each integrated server build passed 21 UGC tests, 49 SQLite tests and 45 selected game
  tests. COP2 passed 19 tests on Windows and 18 on Linux. The JavaScript pose fixture
  passed under Node on Windows. Both private-client smoke tests passed.
* A live loopback SQLite deployment served nine SD0 downloads for three brick models and
  three modular builds. Their inflated data matched the database checksums and lengths.
  Two rocket records shared a combination. A server restart reused the files without
  making new jobs. Saved raw and SD0 inputs stayed byte-identical.
* The 52-brick dragon statue went from 21,972 to 6,826 triangles at the highest detail
  in a 5.586 s CPU job with two COP2 threads. A separate Windows worker invocation took
  0.869 s with all six dispatches on the GPU. These are individual observations.
* A malformed job exhausted three attempts. A one-second timeout stopped a worker and a
  subsequent job succeeded on each platform. Live edits and deletion during processing
  discarded stale results. Preview requests returned PNGs and modular assembly meshes.
  Changing a rocket preset left the car alone. A combination override took precedence.
  Resetting the player-model preset reproduced all three DDS files byte for byte.
* On 19 December 2026 the first property load exposed a Windows release build crash in the
  component whitelist. ModelComponentTests.PhysicsFollowsModelBehaviors reproduced it. After
  the fix the world loaded clone 1. Christopher reported “Yeah, collision works. I restarted
  the client and came back, looks the same to me.” The initial and repeat dragon requests
  both returned HTTP 200. Both visits left the same local NIF (1,019,031 bytes), different
  from the served mesh (786,858 bytes). Identical appearance does not identify the drawn mesh.
* Persistent optimized mesh caching is deferred. See the [comparison and reproduction
  notes](Cop2-cache-investigation.md). The active path prioritizes first-visit collision
  and can redownload the same optimized NIF. A different local NIF is expected after
  local generation.
* On 19 December 2026 the owner built and saved four models on Block Yard with the
  restored delivery path. Each save produced a placed LOT 14 linked to its own source.
  COP2 completed all four on the first attempt. The world logged four live switches and
  the client received four NIF responses (HTTP 200). All four cached NIFs matched the
  served meshes and had local collision files. Each served NIF and DDS matched its
  recorded checksum and size. The placed models had no observed DDS request yet.

  | Bricks | Triangles before | Triangles after | Processing seconds |
  | ---: | ---: | ---: | ---: |
  | 24 | 9,312 | 1,144 | 3.604 |
  | 103 | 40,972 | 7,299 | 16.912 |
  | 295 | 87,419 | 47,021 | 18.637 |
  | 2 | 472 | 466 | 0.394 |

* On 20 December 2026 the tester confirmed an edit in the unmodified client.
  "I edited a custom model and everything worked right. The model regenerated properly with a new icon in my inventory."
  During that session the world switched to the served mesh for model 1152921504606848888.
  The client downloaded its NIF at 00:34:45 and its DDS at 00:34:47, both with HTTP 200.
  This verifies an in-session refresh. Cross-session reuse remains a separate check.
* Browser UI,
  MySQL runtime, deployment under sustained
  concurrent load and end-to-end GPU service operation remain unverified. Server HTTP checks
  alone cannot establish which mesh is drawn or whether the client reuses it.

## Inventory diagnostics

On 20 December 2026 the lab owner requested “Get the diagnostic logging set up on the lab server and I'll let you know when it happens again.”

Set `inventory_trace=1` in worldconfig.ini before starting WorldServer. The setting defaults to off. Remove it or set it to 0 and restart the worlds to disable it. Look for `[inventory]` in the affected world's log. The ms field is Unix time in milliseconds. The world-ready entry confirms the setting was read.

Follow the item ID from the Items or Models bag through slot changes, equip requests and decisions. Loading an inventory also produces add entries. For a custom model, use the pickup or place-request entry to associate its inventory ID with its blueprint. Compare icon-request and icon-manifest-sent with the existing UgcServer Client download entry for that blueprint's DDS file. A cache hit may have no HTTP download. A manifest response alone does not prove the client displayed the icon.

For a failed click, check the requested ID against the current Thinking Cap (LOT 6086) and recent model removals. A missing equip-request only tells us the handler did not record that request. The trace cannot observe client UI events.
