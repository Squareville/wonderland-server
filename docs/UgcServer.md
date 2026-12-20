# UGC Server

`UgcServer` runs COP2 to optimize Brick-by-Brick models and render 128 × 128 DDS
icons for models, cars, and rockets. It serves meshes, icons, and saved LXFML over
HTTP. The client builds collision locally.

Set `enable_ugc_server=1` in `masterconfig.ini` to start the service with
`MasterServer`. The default is off. The master restarts the service if it loses
the connection. See [COP2 setup](Cop2.md) for installation and testing.

## What the client asks for

The client (1.10.64) has two ways of fetching UGC files, picked by `UGCUSE3DSERVICES` in its `boot.cfg`. Both use
`UGCSERVERIP`, `UGCSERVERPORT` and `UGCSERVERDIR` (default: the patch server's directory plus `/UserBrickModels`).
Resource types are 0 LXFML, 1 NIF, 2 HKX, 3 DDS.

* `UGCUSE3DSERVICES=7:1` (what this server supports). The folder becomes `UGCSERVERDIR/UGCC<datacenter>/` (the
  datacenter id is `DATACENTERID` in `boot.cfg`) and files are
  * `<folder><type folder><datacenter><blueprint id><.lxfml|.nif|.hkx|.dds>.gz`: the file, gzip compressed. The
    type folder is `3DOPTIMIZED/` for NIF and HKX, `IMAGE128DDS/` for DDS and nothing for LXFML.
  * the same name with `.checksum` instead of `.gz`: `<Checksum><MD5>32 hex digits</MD5><Filesize>n</Filesize></Checksum>`,
    the MD5 and size of the uncompressed file. The client checks the download against it.
  * HTTP 408 makes the client try again later; other errors are logged as failed downloads.
* `UGCUSE3DSERVICES=7:0` (the client's default, without 3D services). The client asks its world for each file's MD5
  and size (`REQUEST_UGC_MANIFEST_INFO`, answered with `UGC_MANIFEST_RESPONSE`, below) and downloads
  `UGCSERVERDIR/BrickModels/UserMade/<id % 1000, 3 digits>/<id, 20 digits><.lxfml|.nif|.hkx|.dds>.sd0`: the file as
  an sd0 stream (the bytes `s` `d` `0` 0x01 0xff, then chunks of a u32 size and zlib data, each inflating to at most
  256 KiB). It inflates it, saves it as `res/BrickModels/UserMade/<id % 1000>/<id><ext>` and checks its MD5 against
  the world's answer; a file it has already is only downloaded again when its MD5 differs. HTTP 408 makes it try
  again later. The worlds answer from checksums the UGC server stores (`ugc_file_checksums`), and the UGC server serves
  the `.sd0` files; see "Without 3D services" below for what keeps this off by default.

### Manifest packets

Both are plain packets (not game messages); offsets are after the 0x53 byte and the header (connection type, message
id, a padding byte).

| Packet | Layout |
| --- | --- |
| `REQUEST_UGC_MANIFEST_INFO` (world message 27), client to world | u64 blueprint id, u8 resource type (16 bytes after the 0x53). Sent by `SendRequestUGCManifestInfoPacket` when the client needs a blueprint's file and 3D services are off. |
| `UGC_MANIFEST_RESPONSE` (client message 60), world to client | u64 blueprint id, u8 resource type, then 21 bytes of manifest info: u8 valid, u32 size of the inflated file, 16 bytes MD5 of it. The client ignores an answer that isn't exactly 37 bytes after the 0x53 (`PacketHandler_MSG_CLIENT_UGC_MANIFEST_RESPONSE`). |

The answer is cached per blueprint and type (the same message the 3D services `.checksum` download produces). With
it, the client uses a file it has when its MD5 matches and downloads it otherwise; with valid 0 it uses a file it has as
it is and downloads it only when it has none. Structs: `WorldPackets::RequestUgcManifestInfo`,
`ClientPackets::UgcManifestResponse` (`eUgcResourceType`).

The blueprint id of an inventory item's icon (`LWOInventoryComponent_Client::LoadBlueprintIcon`) is the item's
`blueprintid` config when it has one (Brick-by-Brick models, LOT 6662), else its subkey (cars and rockets: their
`ugc_modular_build` id, which DLU gives them as subkey when they are built). Cars and rockets from before builds were
stored had subkey 0 and no build row, so the client never asked for their icons: see "Cars and rockets from before
builds were stored" below.

A placed model (LOT 14) always loads its blueprint's NIF, HKX and LXFML through these requests; see "Models without
3D services" for how the worlds answer them.

Client settings (`boot.cfg`) for a server at 203.0.113.5 with the default port, with 3D services:

```
UGCUSE3DSERVICES=7:1,
UGCSERVERIP=0:203.0.113.5,
UGCSERVERPORT=1:2008,
UGCSERVERDIR=0:/ugc,
DATACENTERID=1:150,
```

and without them (the client's default mode; `ugc_manifest=1` on the server):

```
UGCSERVERIP=0:203.0.113.5,
UGCSERVERPORT=1:2008,
UGCSERVERDIR=0:/ugc,
```

**Every line of `boot.cfg` needs its trailing comma.** One line without it (e.g. `AUTHSERVERPORT=1:1500`) makes the
client reject the whole file: its log says "No boot configuration found; it's likely that the working directory is
incorrect." and it silently uses its built-in defaults for everything (the patch and UGC servers at
`http://127.0.0.1:80/lwoclient`). The client reads `boot.cfg` only when it starts. `UGCSERVERIP`, `UGCSERVERPORT` and
`UGCSERVERDIR` default to `PATCHSERVERIP`, `PATCHSERVERPORT` and `PATCHSERVERDIR` + `/UserBrickModels`
(`LWOResMgr2Interface::DownloadThread_Run`). A UGC server on the same address and port as the patch server
shares its connection ("UGC site Info: Sharing main download connection" in the client's log); otherwise the log shows
"UGC site Info: Host '...' - Connected '...'".

### Client compatibility

Use `UGCUSE3DSERVICES=7:0` with client 1.10.64. This lets the client build
collision from the LXFML supplied by the world. With `UGCUSE3DSERVICES=7:1`,
the client expects all model files over HTTP and placed models can fail to appear.

If the client ignores the configured address, check every trailing comma in
`boot.cfg` and restart the client. A connection failure (status 0) logs the
player out. For HTTP errors such as 404, the client reports `UgcDownloadFailed`
to the world (message 120). Look for `Client download <path> -> <status>` in
the UGC server log.

## Processing

`UgcServer` passes COP2 a copy of the saved LXFML. COP2 removes hidden faces,
varies brick colors, and bakes vertex lighting for three levels of detail.
Players download the finished NIF. The dashboard also keeps an unlit copy for
comparison and a PNG preview of the inventory icon.

COP2 renders the first icon and later redraws from the same exported NIF, using
the model ID as the seed. Only glow data stored in the NIF affects the icon.

For cars and rockets, the server sends `assemblyPartLOTs` to COP2. COP2 looks up
the parts in the unpacked client and assembles them for rendering. Builds with
the same normalized part list share an icon. Regenerate these icons after
changing the client assets.

### Processing options

Set `cop2_backend` in `ugcconfig.ini` to `cpu` (default), `gpu`, or `auto`.
GPU baking requires a Vulkan build and compatible hardware. Icons always
render on the CPU. Use **Make again with** in the dashboard or run
`/reprocessproperty gpu` to override the setting for one run.

The icon editor starts with the server defaults and applies the type preset,
then any override for the individual model or part combination. Without custom
settings, COP2 uses the camera and lighting for that build type. Previews leave
published icons unchanged. After editing a preset, select **Draw all icons of
this type again** to update existing icons.

## Storage

Files live under `ugc_output_dir` (default `ugc` next to the server binaries):

```
ugc/models/<id % 1000>/<id>/model.nif.gz, model.nif.checksum, model.nif.sd0, icon.dds.gz, icon.dds.checksum,
                              icon.dds.sd0, icon.png, model.noao.nif.gz, stats.json, previous.icon.png,
                              previous.model.nif.gz, previous.model.noao.nif.gz, previous.stats.json
ugc/modular/<combination id % 1000>/<combination id>/icon.dds.gz, icon.dds.checksum, icon.dds.sd0, icon.png, combo.json
ugc/.checksums-stored
```

Every file the client downloads is written three ways: `.gz` and `.checksum` for 3D services and `.sd0` (dCommon's
`Sd0::Compress`) without them. When a worker writes an item, the checksums of its `.sd0` files (MD5 and size of the
inflated file, from the `.checksum`) go back to the main thread, which stores them in `ugc_file_checksums` for the
worlds. Items made before this get their `icon.dds.sd0` (from `icon.dds.gz`) and their icon's checksum once, a few per
tick on the main thread when the server starts; `.checksums-stored` marks that done. Their `.nif` gets its `.sd0` and
checksum when the model is made again; until then the worlds send such a model's LXFML (no `model.nif` checksum, see
"Models without 3D services").

A model's files are written to a temporary folder and renamed into place, so a half written model is never served.
Meshes are only stored compressed (a model took about 18 MB when the .nif was kept uncompressed beside its .gz, so the
2 GB cap held about 110 models and the server kept evicting and remaking them); the dashboard's copies are inflated
when it asks. When an item is made again, its icon, mesh and stats of the version before are kept as `previous.*`.
`ugc_max_storage_mb` (default 2048, 0 for no limit) caps the folder: when it is over, the models whose files were used
longest ago are deleted. Their rows stay `is_optimized = 1`; when something asks for their files the server sets
them back to 0 and makes them again (the request answers 408 meanwhile), so deleted files are only made again when
wanted. A combination's files are deleted like any others even while builds share them: the next request for any of
those builds makes them again.

### Deleting and purging

The dashboard can delete stored files (the UGC server does it on its main thread and says how many bytes it freed):
one item's, every item matching a filter (kind, state, owner, made more than N days ago, not asked for in N days) or
all of a kind (typing `PURGE ALL`). Afterwards the rows stay made (made again when a game client asks), are queued to
be made now, or are marked failed with "Deleted from the dashboard". Items being made at that moment are skipped, so a
worker never writes into a folder being deleted.

## Database state

Migrations `dlu/mysql/81_ugc_processing.sql` and `dlu/sqlite/64_ugc_processing.sql` (the MySQL one only adds columns
that aren't there yet).

`ugc`: `is_optimized` (existing) is 0 until the model has been processed, 1 once its files are made, 2 when processing
failed, 3 when there was nothing to make (the model has no bricks; not a failure, never retried, counted and shown as
"empty", answered with 404 like HKX so the client doesn't wait; migrations 87/70 move the rows that had failed only for
that). The names come from `IUgc::eProcessState` (`IUgc::ProcessStateName`). New: `processed_at` (Unix seconds of the last attempt), `process_attempts`, `process_error` (the last failure's
reason, empty when none). `bake_ao` (existing) records whether lighting was baked into the model. Changing a model's
LXFML (`UpdateUgcModelData`) sets it back to unprocessed.

`ugc_modular_build`: new `is_optimized`, `processed_at`, `process_attempts`, `process_error`, meaning the same.

Migrations `dlu/mysql/88_ugc_model_stats.sql` and `dlu/sqlite/71_ugc_model_stats.sql`: `ugc.brick_count` and
`ugc.triangle_count`, what the UGC server counted when it made a model (its bricks, and the triangles of the made
mesh's most detailed level, from `stats.json`; 0 until it has), so the dashboard can sort models by size.

Migrations `dlu/mysql/86_ugc_debounce_icon_settings.sql` and `dlu/sqlite/69_ugc_debounce_icon_settings.sql`:
`ugc.process_after` and the table `ugc_icon_settings` (`target`: `kind:<kind>`, `model:<id>` or `combo:<key>`; `params`
JSON; `updated_at`).

Migrations `dlu/mysql/89_ugc_file_checksums.sql` and `dlu/sqlite/72_ugc_file_checksums.sql`: the table
`ugc_file_checksums` (`kind` 0 a player model, 1 a combination of car or rocket modules; `storage_id` the model's ugc
id or the combination's id; `file` `icon.dds` or `model.nif`; `md5`, 32 lowercase hex digits, and `size` of the inflated
file), written by the UGC server whenever it writes a file, and `ugc_modular_build.combination_id`, the combination a
build shares its files with (0 until the UGC server has seen the build: it fills them in for existing builds when it
starts, -1 when the modules can't be told). `IUgc::GetUgcFileChecksum(blueprint, file)` looks a blueprint up as a model
first, then as a build through its combination.

Migrations `dlu/mysql/90_ugc_process_time.sql`, `91_ugc_process_diagnostics.sql` and `dlu/sqlite/73`, `74`:
`ugc.process_ms` (wall time of the last make), `ugc.process_cpu_ms` (the worker thread's CPU time) and
`ugc.process_memory_kb` (the estimated memory it needed), and the same on `ugc_modular_build`; the dashboard's Took,
CPU and RAM (est.) columns. A make's time includes its icon's. When only a model's icon is drawn again (the icon
editor's Draw all icons of this type again), its `stats.json` gets the new icon's time (`ms.icon`, and `ms.total`
changed by the difference) and `process_ms` and `process_cpu_ms` change by the same difference (the icon is drawn on
one thread, so its time is taken as its CPU time).

Migrations `dlu/mysql/92_ugc_triangles_before.sql` and `dlu/sqlite/75_ugc_triangles_before.sql`:
`ugc.triangle_count_before`, LOD 0's triangles before hidden faces were removed (the dashboard's Saved column).

Migrations `dlu/mysql/94_ugc_priority.sql` and `dlu/sqlite/77_ugc_priority.sql`: `ugc.priority`, 1 for models staff
asked to be made again (made before any other, cleared once made).

Migrations `dlu/mysql/99_ugc_process_options.sql` and `dlu/sqlite/82_ugc_process_options.sql` (see "Processing
options"): `ugc.process_options`, the options staff picked for a model's next make (empty: the settings'; cleared once
it isn't pending), `ugc.made_options`, what made its current files, and the table `ugc_process_runs`, one row per
successful make of a model (`ugc_id`, `options`, `made_at`, `process_ms`, `process_cpu_ms`, `hsr_ms`, `ao_ms`,
`icon_ms` from its `stats.json`, `bricks`, `triangles_before`, `triangles`).

### Cars and rockets from before builds were stored

Migrations `dlu/mysql/98_modular_build_ids.sql` and `dlu/sqlite/81_modular_build_ids.sql` (run by
`ModularBuildIdMigration`, after the SQL migrations): every saved item with modules (`x@ma`, assemblyPartLOTs; only
modular builds have them) and no subkey gets what a new build gets (`ModularBuildFinish`): a persistent id (from
`object_id_tracker`, with the character bit, as `ObjectIDManager::GetPersistentID`) as its subkey (`sk`) and a
`ugc_modular_build` row with its modules and the character as owner. The character's XML is written with
`UpdateCharacterXml` (a world still holding an older copy can't save over it). The UGC server then makes their icons
like any other build's. Characters that load later with such an item (a database from before the migration, restored
XML) get the same when they load (`InventoryComponent`, `AssignModularBuildId`). Mail attachments are not changed.

## Without 3D services (`UGCUSE3DSERVICES=7:0`)

`UgcManifest` handles `REQUEST_UGC_MANIFEST_INFO` when `ugc_manifest=1`.
The world looks up the checksum in the database and returns
`UGC_MANIFEST_RESPONSE`. Model requests get an immediate response.

Opening the Models tab requests icons for custom models, cars, and rockets.
If an icon is missing, the world asks the queue to process the model early
and checks for its checksum every five seconds. It holds up to 512 requests
for 15 minutes and drops them on disconnect.

The client requests `BrickModels/UserMade/<bucket>/<id>.<ext>.sd0` under
`client_path`. The server also accepts the default `/lwoclient/UserBrickModels`
prefix, other paths ending in `/UserBrickModels`, and requests at the root.
Configure the client's UGC endpoint before enabling manifests.

### Models without 3D services (`ugc_manifest_models`)

Enable `ugc_manifest` and `ugc_manifest_models` in `sharedconfig.ini` to serve
optimized meshes. Both settings default to 0.

#### Property loading

For a placed model (LOT 14), the 1.10.64 client uses `blueprintid` to request
the LXFML, mesh, and collision data. The client waits indefinitely for missing
manifest responses. It caches valid entries until replaced and retries invalid
entries after 300 seconds.

Before creating the placed objects, `UgcManifest::OnPropertyLoading` sends the
checksum for each optimized NIF. This replaces any checksum left by the client's
local build. The world handles subsequent requests as follows.

| Request | World response |
| --- | --- |
| Optimized mesh | Send the NIF checksum. The client downloads the file if its local copy differs. |
| Saved source | Send the MD5 and size of the uncompressed LXFML. |
| Collision | Send the LXFML in `BlueprintSaveResponse` so the client can build collision locally. |
| Model still processing or optimized meshes disabled | Send the source once per client and blueprint within a 10-second window. |
| Unknown blueprint | Return `valid=0`. |

The client's local build can replace the downloaded NIF and checksum on disk
while the optimized mesh remains visible. This explains why a later visit can
download the same mesh again. See [Property mesh caching](Cop2-cache-investigation.md).

#### Updating a visible model

When the NIF checksum changes, `UgcServer` sends `UGC_MODELS_MADE` to the master,
which forwards the blueprint IDs to the worlds. Each world updates the clients
that can see the model. Rebuilding an identical file after eviction skips this step.

1. Send the new NIF checksum before `NotifyClientUGCModelReady` (message 909).
   The client clears the cached resources for that blueprint but keeps its manifest.
2. Wait 1.5 seconds, remove the placed copies for that client, and recreate them
   one second later. The new objects use the downloaded mesh and local collision.

After a Brick-by-Brick save, the builder gets the update as soon as the mesh is
ready. The save delay below still applies. For property loads and other source
requests, the world waits 30 seconds after sending the LXFML to give the client's
local build time to finish.

If a player picks up the model or moves out of view, the world keeps the pending
update until delivery or disconnect. Placing the model or bringing it back into
view triggers another check. A collision request alone does not trigger a new
update for a mesh already delivered.

#### Reprocessing a property

At GM level 8, run `/reprocessproperty` or `/reloadpropertymodels` to queue all
brick-built models on the current property at high priority. Optionally append
`cpu`, `gpu`, or `auto`. The world checks progress every five seconds. When the
queue for the property clears or 15 minutes pass, the world sends the checksums
and reloads the property for everyone in that instance. This replaces individual
mesh updates during the bulk operation.

### Waiting while the owner is still building

Each save resets the delay for the owner's pending models. Set
`ugc_debounce_seconds` in `sharedconfig.ini` to change the delay (default 120
seconds, 0 for immediate processing). A client request, the owner leaving the
world, or a dashboard reprocess can end the wait early. The database stores the
deadline in `process_after`, so it survives a restart.

The server polls every `poll_interval_ms` (default 2000). It takes priority
jobs first, then models with fewer attempts, then newer models. Cars, rockets,
and priority jobs go to the front even when the regular queue is full.

### Queue on property save (`queue_on_property_save`)

By default, the worker processes only pending models with `ugc.queued = 1`.
Saving a model, saving a property containing it, or requesting a reprocess
sets this flag. Existing rows start at 0 after migration (MySQL 104, SQLite 87).
Disabling this setting makes the entire backlog eligible for processing.

### Marking models for processing (for code that writes `ugc` rows)

* A new row needs nothing: `is_optimized` defaults to 0 (`InsertNewUgcModel` writes 0, its `process_after`, and
  `queued = 1`).
* When a model's LXFML changes, `UpdateUgcModelData` sets `is_optimized = 0, process_attempts = 0, process_error = '', queued = 1`
  in the same statement. Anything that writes `ugc.lxfml` another way must do the same, or call
  `ResetUgcModelProcessing(id, false)`.
* Deleting the row is enough when a model is deleted; its files are left until the storage cap removes them.
* The same holds for `ugc_modular_build` (`InsertUgcBuild` rows start at 0; `ResetModularBuildProcessing`).

### Brick-built pets (experimental)

With both manifest settings enabled, set `ugc_quadrupeds=1` on the worker
and worlds. Use a COP2 build with `--embed-pet-idle`. Reprocess existing
models to classify them. The worker records the result in `made_options`
and leaves the source alone.

The server treats a completed quadruped as a model while building. Outside
build mode, double-clicking its Models bag item asks the server to summon
or dismiss it in zones that allow pets. Entering build mode puts it away.
Each new save is classified from its bricks, regardless of the old item.

The downloaded mesh loops one idle clip. The server runs the pet's movement
and ownership logic. The client sees a model and has no stock pet action
menu or walk animation selection. Test on an isolated server first.

## Threads and budgets

Each worker runs one COP2 process in a private temporary directory. The main
thread handles the database and network traffic. Before publishing output, it
checks that the source, attempt, and requested backend still match the job.
It discards results for deleted or superseded saves. If a crash interrupts
publication between database and file updates, reprocess the affected models.

Set these options in `ugcconfig.ini`.

| Setting | Default | Purpose |
| --- | ---: | --- |
| `worker_threads` | 1 | Maximum concurrent jobs |
| `cop2_threads` | 2 | CPU threads per job |
| `max_cpu_percent` | 25 | Share of total CPU available to workers |
| `worker_nice` | 10 | Linux worker priority |
| `max_memory_mb` | 0 | Memory budget divided among workers, 0 for unlimited |
| `cop2_timeout_seconds` | 300 | Time limit per invocation |
| `max_attempts` | 3 | Total attempts before marking a job failed |
| `max_model_bricks` | 0 | Brick limit per model, 0 for unlimited |
| `cop2_max_rays` | 0 | Ray budget per job, 0 for unlimited |
| `cop2_samples` | 64 | Samples per pixel for icons |
| `cop2_super_emissive` | 0 | Set to 1 to bake glow and emitted light into vertex colors |
| `poll_batch` | 32 | Batch size for queue polling |

Windows uses Job Objects and below-normal process priority. Linux samples child
CPU usage, so short bursts can exceed the target. Linux memory limits apply to
virtual address space, which can be much larger than resident memory.

## HTTP

`port` (default 2008) on `listen_ip` (default 0.0.0.0, the client has to reach it). All GET, no authentication (the
files are what every player on a property sees anyway):

* `<client_path>/UGCC<dc>/<dc><id>.lxfml.gz|.checksum`, `<client_path>/UGCC<dc>/3DOPTIMIZED/<dc><id>.nif.gz|.checksum`,
  `<client_path>/UGCC<dc>/IMAGE128DDS/<dc><id>.dds.gz|.checksum` for the client (`client_path`, default `/ugc`, is
  the client's `UGCSERVERDIR`), and the same under `/lwoclient/UserBrickModels` (the path the client really uses, see
  above). HKX answers 404. The LXFML comes from the database. A model that exists but isn't made yet (or was evicted) is moved to
  the front of the queue and answers 408 so the client asks again.
* `<client_path>/BrickModels/UserMade/<id % 1000>/<id, 20 digits>.<lxfml|nif|hkx|dds>.sd0`, the same under
  `/<folder>/UserBrickModels` and at the root, for clients without 3D services (see "Without 3D services"); 408 and 404
  as above.
* `/files/model/<id>/<file>` and `/files/modular/<id>/<file>` for the dashboard (`icon.png`, `model.nif` and
  `model.noao.nif` (inflated), `stats.json`, `combo.json` and `previous.` versions), not cached by browsers.
* `/admin/preview`, `/admin/assembly`, `/admin/regenerate-icons`, `/admin/delete` (POST, JSON) for the dashboard only:
  they need the header `X-Ugc-Admin-Key` with the master password. A preview draws an icon with given values (the
  whole pose included) on a worker (ahead of the queue, within the CPU and memory budgets) and returns the PNG without
  storing it. `assembly` (`{modules}`) returns a combination's assembled mesh as a .nif, put together exactly as for
  its icon and already turned by the build type's `AdditionalModelRotation`, made on a worker the same way and kept in
  a small cache (the last 32 combinations, at most 64 MB), so the editor can show what the icon renderer draws.
  regenerate-icons draws every stored icon of a kind again (player models' from their stored .nif, nothing else is
  made); delete is described under Storage.
* `/status`: JSON with the queue length, what the workers are doing and totals since start.

Mongoose streams files from disk with an ETag and `Cache-Control: no-cache`.

### Offline processing

Run either command from the server directory to test a single build without a
database. The last argument overrides the configured backend for that run.
Omit it to use the default. The model command accepts LXFML or SD0 input.

```sh
UgcServer --make-model model.lxfml output cpu
UgcServer --make-modular "1:4713+1:4714+1:4715" output cpu
```

## Dashboard

The UGC server is a server like auth and chat: master starts it when `enable_ugc_server=1`, starts it again when its
link drops, passes settings reloads to it and waits for it on shutdown, and tells the dashboard about it in the server
list (enabled, connected, process ID). On the dashboard it shows on the home page (Server Status, and a UGC Server card
for `health_view`: up time, waiting/made/failed, busy workers and storage), on Server Health (uptime history and the
Servers table with its process memory and CPU), on Diagnostics (its packets and HTTP requests, from the traffic report
it sends every 5 seconds with its workers, totals and storage), in the `server` webhook alerts when it goes down or
comes back, in the System Log (`UgcServer_*.log`) and crash dumps (`Crash_UgcServer_<start time>_<pid>.log` in `dump_folder`), and in
Prometheus (`darkflame_ugc_up`, `darkflame_ugc_items`, `darkflame_server_ugc_*{server="ugc"}`). See docs/Dashboard.md.

The UGC Server page (`/ugc`, **UGC** in the menu under Properties; `properties_view` to look, the new `ugc_manage` permission to make
things again and to save icon values) reads the database: counts per state for models and for cars and rockets, and the
items as a gallery of their icons or a list. Player models are listed one by one (owner, state, attempts, last attempt,
bricks and triangles, file name, failure reason). Cars and rockets are listed as **assemblies**, one per combination of
modules however many builds use it (the UGC server makes one icon per combination). The List view gives both the same
columns and sorts (assemblies have no Saved): Icon, ID and Owner (an assembly's newest build and its creator, and how
many other owners), State (an assembly is made when any build of it is), Made, Took, CPU and RAM (an assembly's: the
latest make of any of its builds, and the cost of the make the UGC server did for it; builds that shared the made icon
cost nothing), Size (bricks and triangles; an assembly's module count), File (the file name; an assembly's build type,
named after the type's assembly object in `ModularBuildComponent`, and its modules) and Where: for a model where it is
(below), for an assembly how many builds and owners use it. Owners link to their character and, with `accounts_view`,
account.

Both lists are paged on the server (`GET /api/ugc?kind=model|modular&q=&state=&type=&sort=&page=&size=`, with the
total; `where=1` adds each model's whereabouts; while searching, `matches` says how many of each kind match, shown on
the kind buttons), with numbered pages, first and last, a page to jump to and a page size kept per user. The search box takes
plain text (names, owners, ids) or field prefixes: `owner:`, `account:`, `property:`, `name:`, `lot:` or `module:` (a
LOT, or for assemblies a module's name), `id:`, `state:` and `kind:` (a car or rocket type). Models sort by newest,
oldest, most bricks, most triangles, recently made, slowest, most CPU, most RAM, most triangles saved, owner or file
name; assemblies the same (most modules for most bricks, no triangles or saved) and by most builds. The kind,
search, filters, sort, page and view are kept in the address, so Back and Forward and shared links work. The search
is `UgcLookupSql` (the same on MySQL and SQLite, `IUgcLookup::ListUgc`); assemblies are grouped
from the builds (`UgcAssemblies`). Buttons make one item, the failed ones or everything again (these only reset the
columns; the UGC server picks the rows up); for models, **Make again with…** picks other processing options for that
make only, and the toolbar says what new makes use (see "Processing options"). A model's window lists every make of it
(`ugc_process_runs`, `/api/ugc/:id/runs`) with what made it and its times, to compare the options on one model.

An assembly opens with its modules, the icon editor and **References**: the builds that use it (`GET
/api/ugc/assembly/builds?modules=&q=&page=`), with owner character and account, state and where each is (placed on a
property, in a mail, in its creator's inventories; the same lookup as the models' Where), paged and searchable. A link
to a build, `/ugc?item=<build id>&kind=modular` (what the property and character pages link to), opens its
assembly (`GET /api/ugc/assembly/of/<id>`) with that build highlighted in References.

**The icon editor** (on every opened item, and per type under **Icon presets per type**, which opens each type on an
example: the newest made player model, the most used combination of each car or rocket type) is one panel for
everything an icon's look can be set to, all from the parameter list (`GET /api/ugc/icon/params`, with each
parameter's group):

* A 3D view (three.js) of the player model's made .nif (`/api/ugc/mesh/<id>?lod=0`, what its icon is drawn from) or of
  the assembly (`GET /api/ugc/assembly?modules=`, the UGC server's assembled .nif converted by the dashboard), seen
  through the icon renderer's own camera: `static/js/ugc-pose-math.js` is `UgcIconPose` in JavaScript (the same
  perspective, turn order, framing and crop; both are checked against one fixture, `tests/dUgcTests/
  ugc-pose-fixture.json`, by gtest and by node). The view shows a little more than the icon, with the icon's square
  outlined, so it matches the preview beside it. Dragging moves the camera around the model, turns the model (Ctrl+
  drag, or the Turn model mode; Alt+wheel rolls it), moves the sun (Alt+drag, shown as an arrow) or shifts the model in
  the icon (Shift+drag or right drag); the wheel changes the border. The light in the view is close to the icon's
  (world light, sun, fill, exposure, contrast) but has no shadows or highlights: the preview is the real thing.
* Sliders for every parameter, grouped (camera, border and shift, model turn, sun, light, look), kept in step with
  the view both ways.
* A live preview drawn by the UGC server (`POST /api/ugc/icon/preview`, sent a moment after the last change).
* Save as the preset for the item's type, save for this model or combination of modules, go back to the type's
  preset or the default settings, remove the item's own values, and draw every icon of the type again. Saving needs
  `ugc_manage` and is written to the audit log.

**Settings** for the UGC server have their own category on the Settings page (serving, processing, models, storage,
icons) and the UGC page shows each section beside what it changes (processing, models and serving under the server
status, storage with the purge tools, icon defaults with the presets), for those with the `settings` permission.
Both read the settings catalog and save the same way (the servers reload at once; settings marked restart are read
when the UGC server starts), and each links to its entry on the Settings page (`/settings#ugcconfig.ini/<name>`).

Everything from the UGC server goes through the dashboard, which reaches it at `ugc_internal_url`
(`dashboardconfig.ini`; empty: `http://127.0.0.1:2008`, the same machine), so the page works from wherever the browser
is: `/api/ugc/server/status` (its `/status`, kept 2 seconds), `/api/ugc/files/<kind>/<id>/<file>` (kept 15 seconds)
`/api/ugc/mesh/<id>?lod=&version=current|previous&ao=0|1` and `/api/ugc/assembly?modules=` (its NIFs converted by the
dashboard's worker threads with the scenery viewer's NifFile conversion). The fetches run on the dashboard's worker threads. `ugc_public_url` is
only used for an "open on the UGC server" link.

The status box shows the queue, workers, CPU (with its limit), memory, the jobs' estimated memory (with its limit) and
whether the workers are throttled or paused. Clicking an item opens the viewer: the generated NIF in 3D (any LOD, now
or before it was made again, with wireframe, vertex colors and baked lighting switches), the LXFML as built beside
it, the icon now and before, and the stats (triangles per LOD before and after hidden faces were removed, how many
were removed, vertices, shapes, timings, with the change since the version before).

### Finding creations and showing them elsewhere

The UGC page's search is the one search for creations (it replaced the UGC Search page; `/ugc_search?q=` redirects
to `/ugc?view=list&q=`). A number matches the UGC / blueprint id, a placed model's object id, the property it is placed
on, the creator's character or account id, or a LOT (a model placed as that LOT, or a car or rocket with that module);
text matches the creator's character and account names, property names, the name and description a player gave a
placed model and the upload's file name. A model's Where (`UgcLinks::Whereabouts`) is where it is: placed on a property
(from `properties_contents`, with the name the player gave it there and a link to that model in the property's 3D view),
attached to a mail (a model item's blueprint in the attachment's config; for a car's or rocket's build, its subkey) or
in its creator's inventories (their saved XML, looked at for the 25 first creators on a page); anything else is "Not
found" (traded, sold or deleted). `GET /api/ugc_links/search?q=` (API) answers the same search for both kinds at once.

The property page and the character page link to a creation on the UGC page as
`/ugc?item=<id>&kind=model|modular`, for the page to open that item.

What the UGC server made shows on the pages that show a creation, to whoever may view that page:

* The property page: each player-built model's icon, state and link (`GET /api/ugc_links/property/<property id>`).
* The property 3D view: made models are drawn from their NIF (`GET /api/ugc_links/mesh/<ugc id>?property=`),
  switchable with **Generated models** (see docs/Dashboard.md); the rest from their LXFML.
* The character page's inventories: creations get their icon and link (`GET /api/ugc_links/character/<character id>`).
  A model item is known by its blueprint (`blueprintid`, which the item now keeps in its saved config as `x@bp`); a car
  or rocket by its subkey (its `ugc_modular_build` id).

Icons come from `GET /api/ugc_links/icon/model|modular/<id>` (the UGC server's `icon.png`, fetched by the dashboard
like the `/ugc` page's files). It is served with `properties_view`, for a creation one of your own characters made, or
with `?property=<id>` / `?character=<id>` naming a page you may view (properties: `properties_view`, or the owner with
`own_properties`; characters: `characters_view`, or your own) that holds it. Until the UGC server has made an icon the
pages show the item's own icon.

## Client checks

Use the [in-game tests](Cop2.md#test-in-game) to verify mesh updates, icons, and
collision. Reprocess any existing models that lack SD0 files or checksums before
testing downloads.
