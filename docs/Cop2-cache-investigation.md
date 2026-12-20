# Property mesh caching in LU 1.10.64

The client can download the same optimized NIF on each visit. When it builds collision
from the saved LXFML, it can overwrite the downloaded mesh and its cached checksum.
The server reuses the existing COP2 output.

## Why the server sends the source on the first visit

The world sends the optimized NIF checksum before it creates the placed models.
When the client requests collision, the world sends the saved LXFML in
`BlueprintSaveResponse`. This lets the client build collision on the first visit.

An earlier experiment (`428bd967`, reverted in `cffcaf9a`) let the client reuse local
collision files. The world replied with `valid=0` so the client could use a cached
file without checking a server checksum. On a cache miss, the client received HTTP
404 and reported `UgcDownloadFailed`. The world then sent the LXFML. After 30 seconds
it sent the optimized checksum and `NotifyClientUGCModelReady`, then recreated the model.

The optimized NIF stayed on disk, but players could walk through newly loaded models
until they left the property and returned. The current server does not expose the
experimental `ugc_local_collision_cache` setting.

## Reproduction

Use the [client cache checker](Cop2.md#check-the-client-cache) and an unmodified
Windows 1.10.64 client. Use new blueprint IDs with identical source data for each
first visit. Reuse the same IDs for repeat visits.

The Block Yard test placed two models per clone at X = -16 and Z = -35 and -55.
The visitor teleported to X = -14.4, Y = 433 and Z = -36.6 and -56.6. The table
shows the Y coordinate reported by `/loc` after landing. Ground level was 432.888.

| Clone | Delivery method | First model | Second model |
| --- | --- | ---: | ---: |
| 4 | Client build, manifests off | 434.876 | 434.878 |
| 5 | Optimized mesh, immediate source delivery | 434.884 | 434.699 |
| 6 | Experimental cache, first visit | 432.888 | 432.888 |
| 6 | Experimental cache, second visit | 434.692 | 434.876 |

All six local collision files existed. Only the experimental first visit left the
player at ground level on both models. File presence alone cannot verify collision.

## Evidence and limits

The December 2026 tests used the same visitor and client for all three cases.
In a separate restart test, four optimized NIFs kept their checksums and timestamps
and the UGC log showed no new NIF requests. With immediate source delivery, the
dragon downloaded on both visits. Its local NIF was 1,019,031 bytes and the server
NIF was 786,858 bytes.

The tests establish the behavior of this server and client combination. No Live
property-load recording was available to confirm the original packet sequence.
These results apply to property meshes only.
