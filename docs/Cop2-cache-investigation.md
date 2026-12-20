# Property mesh caching in LU 1.10.64

Aaron, the reliable path remains the one in 7f7c0333. Send the optimized NIF checksum
before constructing the placed models, and answer the collision request with the saved
LXFML using BlueprintSaveResponse. The client can overwrite the NIF when it builds
collision, so another visit can download the mesh again. The server reuses the existing
COP2 output. This investigation concerns property meshes only. It leaves icon caching alone.

## Decision and branch

Christopher, 19 December 2026

> Preserve the caching experiment on a separate local branch, clean up feature/cop2 and document our findings for Aaron.

The experiment is preserved locally at experiment/cop2-local-collision-cache (ab11fa1d).
The implementation is 428bd967, based on dccdff2e. Compare those two commits to isolate
the code. Only on the experimental branch, set ugc_local_collision_cache=1 alongside
ugc_manifest=1 and ugc_manifest_models=1. Use an isolated client and test database.
The normal build has no experimental setting. No collision files are served or generated
on the server in either build.

## Why the experiment was deferred

UgcManifest::OnRequest answered a placed model's collision lookup with valid 0. The
client could then use a local file without a server checksum. On a cold cache the client
attempted a download. The expected HTTP 404 led to UgcDownloadFailed, then the world
sent the original source once. After BUILD_SETTLE (30 seconds), the world sent the
optimized checksum and NotifyClientUGCModelReady, then reconstructed the model.
This restored the optimized file on disk. The player could still walk through the model.

The control path delivers the source before any failed download. The observed failure
is consistent with the client completing its physics request before local generation.
The exact client state transition remains unverified.

## Reproduction and measurements

Use the [setup and read-only cache checker](Cop2.md#gameplay-acceptance). Compare
the hash of the inflated server NIF, local files, timestamps and HTTP requests. Check
collision by walking into a model and recording /loc after moving onto it. A nonempty
collision file alone is insufficient. Use fresh blueprint IDs for cold visits and the
same IDs after a complete client exit. Let the server log flush before reading counts.

* The experimental cache branch passed 56 game tests including placed model initialization
  and the cache miss packet test, and 21 UGC tests on each platform. The Live failure packet
  in WorldPacketsTests concerns an icon. It does not establish the Live property sequence.
* On 19 December 2026 the lab visitor entered zone 1150 clone 1 with the experimental
  local collision cache enabled. Three models already had local collision. The fourth
  (a new three-brick blueprint) received HTTP 404 for collision, built locally and
  downloaded its optimized mesh a second time after the 30-second delay. All four
  on-disk NIFs then matched the inflated server files. After exiting the Windows client
  completely, starting a new process and visiting the same clone, all four models were
  visible. The UGC log recorded zero further NIF requests. Both hashes and modification
  times were unchanged for all four NIFs and all four local collision files. Movement
  against the pedestal and the new model was constrained after restart. A separate
  comparison in clone 3 placed matching three-brick models 20 units apart, one fresh
  and one cached. On the first visit the player crossed the fresh model even after the
  delayed switch. The cached model stopped movement at X = -16.171. After leaving and
  returning in the same process both blocked movement at X approximately -16.18 with
  the same relative approach. No further NIF download was logged for the fresh model.
* On 19 December 2026 a controlled comparison used the same 1.10.64 Windows client,
  visitor and six previously unseen blueprint IDs with identical source bytes. Each
  clone of Block Yard contained two copies at X -16, Z -35 and -55. After a zone
  transfer the visitor teleported to X -14.4, Y 433 and Z -36.6 and -56.6.
  The table records Y from /loc. Ground height was 432.888.

  | Clone and delivery mode | First model | Second model |
  | --- | ---: | ---: |
  | 4, client build with manifests off | 434.876 | 434.878 |
  | 5, served meshes with local collision cache off | 434.884 | 434.699 |
  | 6, experimental collision cache on | 432.888 | 432.888 |
  | 6, re-entry in the same client process | 434.692 | 434.876 |

  Both fresh cache lookups on clone 6 produced HTTP 404 followed by source delivery.
  All six collision files existed. Only clone 6 retained the served meshes on disk.
  The first-visit collision regression follows the experimental cache path. This
  compares modes in the same server build, not a capture of the historical Live service.

## Next investigation

Test whether the client can report a missing local file before the collision request
finishes. Account history cannot prove a cache hit after a reinstall or a machine change.
Require first-visit collision, no repeat NIF transfer for unchanged models, and correct
collision after editing. Retest with two clients and cleared caches before enabling it.

## Evidence and limits

The Windows runs used an unmodified 1.10.64 executable, laboratory property fixtures and
the same visitor. The dragon downloaded on both baseline visits. Its cached NIF was
1,019,031 bytes versus 786,858 served. The archived experiment passed packet and server
tests on Linux and Windows. No Live property-load capture was available. The DDS failure
fixture in WorldPacketsTests does not establish Live collision behavior.
