# UGC Server

The UGC server turns what players build into the files the game client downloads for them: an optimized mesh
(`.nif`) and a 128x128 icon (`.dds`) for every brick-built model, and icons for modular builds (cars and rockets).
It also serves those files, and the models' LXFML, to the client over HTTP, so the dashboard never has to answer the
client's UGC traffic. It generates no physics (`.hkx`).

It is a separate process like auth, chat and the dashboard: the master starts it when `enable_ugc_server=1` (in
`masterconfig.ini`, default 0) and starts it again when its link to the master drops.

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

### The manifest packets (checked in the client)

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

### What the 1.10.64 client does in practice (checked in the client)

* With `UGCUSE3DSERVICES=7:1` the client downloads a property's models (`.lxfml.checksum`, `3DOPTIMIZED/*.nif.checksum`
  and `*.hkx.checksum` for each). Every failed download is reported to the world as `UgcDownloadFailed` (world message
  120), and the models then don't show (the server makes no `.hkx`, so this mode isn't usable for models).
* With `UGCUSE3DSERVICES=7:0` (the client's own default) the client builds the models itself from the LXFML the world
  sends, and property models load. Opening the backpack's models asks the world for each car's, rocket's and model's
  icon manifest. With `ugc_manifest=1` the world answers (checked: the answers are read and the client goes on to
  download each icon from `BrickModels/UserMade/<bucket>/<id>.dds.sd0` under its `UGCSERVERDIR`).
* Earlier tests concluded that the client ignores the `UGCSERVER*` and `PATCHSERVER*` lines of `boot.cfg` and always
  downloads from `http://127.0.0.1:80/lwoclient`. That was wrong: the test clients' `boot.cfg` had a line without its
  trailing comma, so the client rejected the whole file and used its defaults (see the settings above). The UGC
  server still serves `/lwoclient/UserBrickModels/...` as well as `client_path`, for clients left on the defaults.
* A download that can't connect (HTTP status 0) counts as a UGC connection failure, and the client logs the player out
  for it ("connection failed downloading UGC assets", `MainThread_LogoutDueToConnectionFailures`). Any
  other failure (404, ...) only loses that file and is reported as `UgcDownloadFailed`.
* A NIF the UGC server makes, put in place of one of the game's own models and spawned, renders in the client with its
  colors: the NIFs are written like the game's `res/BrickModels/ndmade` files (nif.xml's 20.3.0.9, user version 0;
  every shape with a material, alpha blending by the vertex alpha, specular off and vertex colors, in that order).
* The server logs every client download with its answer (`Client download <path> -> <status>`), and answers the LXFML
  from the database, so it is never waited for or evicted.

## Processing

Install the tracing-enabled COP2 0.5.0 worker beside UgcServer (`cop2.exe` on Windows or
`cop2` on Linux), or set `cop2_path` in ugcconfig.ini. Use a worker that supports
`--icon-from-nif`, `--unlit`, `--preview` and `--assembly`. The server builds independently
of COP2. Provide an unpacked effective client via `client_location`, including cdclient.fdb,
the brick library and the modular meshes. The worker needs read access and private temporary
space. Run the [acceptance checks](Cop2.md) before enabling downloads.

The UGC worker passes a copy of the saved XML to COP2. It never writes the source row's
LXFML. COP2 generates three levels of detail, removes hidden faces, varies materials,
bakes vertex lighting and draws a 128 px DDS and matching PNG. The unlit mesh is for the
dashboard. Only the baked mesh goes to the client. To keep icon redraws reproducible the
first icon uses the serialized NIF with the same model ID as the redraw seed. For glow,
only information retained in the NIF is available to that render.

Cars and rockets send their native assemblyPartLOTs directly to COP2. The worker resolves
the module records and geometry in the effective client. The server shares one result per
normalized LOT combination. A change to the client assets requires an explicit regeneration.

### Processing options

`cop2_backend` accepts `cpu` (default), `auto` and `gpu`. GPU baking requires a Vulkan
worker and suitable hardware. Icons always render on CPU. `/reprocessproperty cpu` or
**Make again with** overrides the backend once. Old processing options in history are
retained. Legacy queued options use the configured backend. No Blender fallback is run.

The icon editor layers defaults, a type preset and a model or combination override.
With no custom values the pinned COP2 type camera and lighting apply. The editor uses
the established dashboard camera and lighting controls for custom values. Previews are
temporary and never replace published assets. Use **Draw all icons of this type again**
to update existing icons after changing a preset. A model redraw reads its stored NIF.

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

`UgcManifest` (dGame/dUtilities) answers `REQUEST_UGC_MANIFEST_INFO` when `ugc_manifest=1` (`sharedconfig.ini`,
default 0):

* The world's main thread handles the packet (`g_WorldHandlers`), looks the checksum up with one indexed query and sends
  `UGC_MANIFEST_RESPONSE` to that client in the same tick.
* Icons (DDS): an icon that isn't made yet isn't answered: the request waits (at most 512, for 15 minutes) and
  `UgcManifest::Update` (world tick) looks again every 5 seconds, answering once the UGC server has stored the checksum.
  A model still in its quiet period after a save is made right away (`ExpediteUgcModel`), as when a client asks the UGC
  server directly. Waiting requests are dropped when the client disconnects.
* Player models' files (NIF, HKX, LXFML) are always answered at once, see "Models without 3D services".
* No worker threads, HTTP or file reads in the world: the UGC server precomputes the checksums into the database (the
  LXFML's is worked out from the `ugc` row on the main thread and kept).

The UGC server serves `BrickModels/UserMade/<bucket>/<id>.<ext>.sd0` under `client_path`, under
`/<any folder>/UserBrickModels` (the client's default `UGCSERVERDIR`, `lwoclient/UserBrickModels` with its built-in
patch folder) and at the root; `.dds` is a model's icon or a car or rocket build's combination icon, `.nif` a model's
mesh, `.lxfml` the model's LXFML from the database, `.hkx` 404.

It is off by default because a client whose `boot.cfg` doesn't point at the UGC server downloads from its defaults (the
patch server's address, `http://127.0.0.1:80/lwoclient` when that isn't set either) and is logged out when it can't
connect there. Turn it on when the players' `boot.cfg` has `UGCSERVERIP`, `UGCSERVERPORT` and `UGCSERVERDIR` for the
UGC server (see the settings above), or when the patch server's address is the UGC server.

### Models without 3D services (`ugc_manifest_models`)

What the 1.10.64 client does with a placed player model (LOT 14, spawned with `blueprintid`), checked in the client:

* The model's BlueprintComponent (component 42) sets `renderUserGen=1` and `physicsUserGen=1` in the spawn data itself
  when it has a `blueprintid` and no `nif_name` / `hkx_name` (`LWOBlueprintComponent::PrepareConfigData`),
  so the render component always loads the blueprint's NIF (resource type 1) and the physics its HKX (type 2) by
  blueprint id (`ObjectLoader2::LoadRenderComponent`; `LWOBasePhysComponent::LoadHkxDataFromConfig`,
  ). There's no choice between LXFML and NIF on the render side, and the world needn't send `renderUserGen`.
  The ModelBehaviorComponent loads the blueprint's LXFML (type 0) as well (`RequestBlueprintData`).
* Every such request first needs the blueprint's manifest info (`UGCManifest_Base::GetOrRequestManifestInfo`,
  ): a cached entry is used at once (an entry with valid 1 never expires; one with valid 0 expires after
  300 seconds, `UGCManifest_Client::IsEntryExpired`),
  else the request waits and the client sends `REQUEST_UGC_MANIFEST_INFO`. **There is no timeout**: a manifest request
  the world never answers leaves that file, and the model, waiting for good
  (`LWOResMgr2Interface::RequestBlueprintManifestThenLoad`).
* With the answer, the client uses the file it has when its MD5 matches (or the answer's valid is 0 and it has one),
  else downloads it (`LoadBlueprintResource`). A failed download (404) leaves the model without that file
  (no fallback to the LXFML) and is reported as `UgcDownloadFailed` (world message 120, with the status); status 0 logs
  the player out.
* The LXFML the world sends when a property loads (`BlueprintSaveResponse` with local id 0) makes the client build the
  NIF and HKX itself and cache the manifest info of the LXFML, NIF and HKX with its own files' MD5s
  (`LWOBBBInterface::MainThread_ProcessModelResponse`), which answers its own requests, so nothing is
  downloaded. That's how DLU always showed models. The build runs on the client's BBB thread and writes
  `BrickModels/UserMade/<bucket>/<id>.lxfml`, `.nif` and `.hkx`, the paths a download uses
  (`LWOBBBInterface::GenerateModelFromLxfml`). So every LXFML sent to a client replaces a served `.nif` it
  downloaded, on disk and in its manifest cache, once that build is done; a mesh already drawn stays.
* A single-asset flush (ResMgr2 0x2b06, what `NotifyClientUGCModelReady` sends) erases the path from every resource
  cache at once (`ResourceCache::FlushCachedAsset`); objects already drawn keep their mesh.
* A download is tried 3 times; after that the client uses the file it has, if any (its own build), else the model has
  no file (`LWOResMgr2Interface::GetResource`).
* `NotifyClientUGCModelReady` (game message 909, the blueprint id only) to a model: its BlueprintComponent flushes the
  cached NIF, HKX and LXFML of that blueprint and requests the NIF and HKX again
  (`LWOBlueprintComponent::OnNotifyClientUGCModelReady`). It doesn't clear the manifest cache, so the new
  checksum has to reach the client first: a `UGC_MANIFEST_RESPONSE` the client didn't ask for updates its cache
  (`PacketHandler_MSG_CLIENT_UGC_MANIFEST_RESPONSE` caches whatever arrives).
* Live packet captures of a property load weren't available to compare with.

With `ugc_manifest=1` and `ugc_manifest_models=1` (`sharedconfig.ini`, default 0; the dashboard shows it under UGC
serving), the worlds:

* **Property load**: send the LXFML (one `BlueprintSaveResponse`) only for the models whose mesh the UGC server hasn't
  made (no `model.nif` in `ugc_file_checksums`). Made ones are left out: the client asks for their files, downloads
  the served mesh and draws it. Before the models are constructed for the player, the world sends them the served NIF
  checksum of every made model placed there (`UgcManifest::OnPropertyLoading`): after an earlier visit the client's
  cached NIF checksum is its own build's (from the LXFML it got for the HKX, or before the model was made), which it
  would use without asking; with the served one it downloads the served mesh again. Tried and dropped: sending every model's LXFML (the client builds its own NIF and HKX)
  and switching to the served mesh 3 s later with the served NIF's checksum, `NotifyClientUGCModelReady` and the model
  constructed again: the client kept drawing its own build (most likely because its builds of those LXFMLs finished
  after the switch and cached their own NIFs again; see "Waiting for the client's own build").
* **NIF** of a made model: the UGC server's checksum; the client downloads `<id>.nif.sd0` from the UGC server.
* **LXFML** of a made model: the MD5 and size of the stored LXFML inflated (what the UGC server serves as
  `<id>.lxfml.sd0`), worked out once per model and kept.
* **Local collision, default behavior**: the model's LXFML (the UGC server makes no physics). The client builds the model from it and
  loads its own HKX, so served models have collision; the mesh already drawn stays the served one. The build also
  replaces the served `.nif` on disk and its cached checksum (see above), so the next load needs the served checksum
  again (Property load). A valid entry in the running client does not establish that the entry survives a restart.
* **Experimental local cache**. With both manifest settings on, set `ugc_local_collision_cache=1` in sharedconfig.ini
  to test reuse of local collision across game sessions. Only placed, finished models advertised to that connection
  qualify. The world answers the collision manifest request with valid 0 (no authoritative server checksum).
  This allows a local file. When the client reports HTTP 404 for that lookup, the world sends the original source
  once and schedules the standard mesh switch after the build settles. A disconnect clears the lookup state.
  The server neither stores nor produces collision files. Disable the flag to restore the usual source response.
  This experiment assumes a new blueprint ID for changed geometry. A valid 0 response cannot detect stale local
  collision for a reused ID. A Windows 1.10.64 restart test reused all four optimized meshes without another NIF
  request (see docs/Cop2.md). Keep this setting off by default. A new model allowed
  movement through it even after a successful local collision build and mesh refresh.
  Leaving and re-entering the property restored collision without restarting the game.
* **Any model file of a model that isn't made** (e.g. a model someone else just placed, or `ugc_manifest_models=0`):
  the model's LXFML to that client (once per 10 seconds for the three requests), which builds it itself, so a model is
  never left waiting. A blueprint that isn't a player model gets valid 0.
* **Made again**: when the UGC server writes a model's mesh with a different checksum than before (made for the first
  time, or remade after a change), it sends `UGC_MODELS_MADE` (master message 37, the blueprint ids) to the master,
  which passes it to every world. A world with that model placed switches each player the model is shown to
  (`UgcManifest::SwitchClient`): the served NIF's checksum, `NotifyClientUGCModelReady` to each placed copy (the
  client flushes its cached NIF, HKX and LXFML and downloads the served NIF), and 1.5 s later each copy taken down for
  that player and constructed again 1 s after that; the new object draws the served NIF and loads the client's own HKX
  (still cached), so it keeps collision.
* **Waiting for the client's own build**: a player sent the model's LXFML less than 30 s before (`BUILD_SETTLE`: the
  property load, a request for a model not made yet, the owner's brick by brick save) may still be building it, and
  that build would put its own NIF and checksum back after the switch. Such a player is switched 30 s after the last
  LXFML sent to them (`UgcManifest::ServedMeshSwitches`); another LXFML sent meanwhile starts the 30 s again. The
  others are switched at once. This is the common case: another player's client asks for a model the owner just
  placed, gets its LXFML, and the UGC server is told to make that model now (`ExpediteUgcModel`).
  A model made again unchanged (after eviction) isn't sent. Nothing polls: one message per batch of made models.

* **`/reprocessproperty [options]`** (GM 8): every model placed on the property the player is on goes back to the UGC
  server's queue (`ResetPropertyUgcModelProcessing`), with the processing options given for that make (see
  "Processing options"; none: the settings'). The world checks every 5 seconds; once none is pending (or after 15
  minutes) it sends every player in the world the new `model.nif` checksums and transfers them back into the same
  zone and clone. The client loads the property again and downloads the new meshes (its manifest cache has the new
  checksums, which its files don't match). Models of a reprocess skip the "made again" switch.
  The models are queued as priority (`ugc.priority`, also set by the dashboard's Reprocess all models): the UGC
  server takes them before any other model, polls them even when its queue is full and puts them at its front (as
  cars and rockets); the flag clears once a model is made.

### Waiting while the owner is still building

A saved model isn't made right away: `InsertNewUgcModel` stores `process_after` = now + `ugc_debounce_seconds`
(`sharedconfig.ini`, default 120, 0: right away) and moves the owner's other waiting models to that time too, so each
save starts the wait again. The UGC server only takes models whose `process_after` has passed. The wait ends early when
a game client asks for the model's files, when the owner leaves the world or logs out, or when it is made again from
the dashboard. Every save is a new blueprint: versions deleted during the wait are never made. It survives restarts.

The database is the queue: the UGC server looks for rows with `is_optimized = 0` every `poll_interval_ms` (default
2000), `poll_batch` (32) or enough to keep every worker busy at a time: priority rows first (`ugc.priority`, set when
staff reprocess a property: `/reprocessproperty` or the dashboard's Reprocess all models), then the least tried, then
the newest. Cars and rockets and priority models are polled even when the queue is full and go to its front. Worlds
need no change to have new models processed. Rows that failed are tried again up to
`max_attempts` (default 3) times. Reprocessing (dashboard) sets rows back to `is_optimized = 0, process_attempts = 0`.
No master messages are needed for any of it.

### Queue on property save (`queue_on_property_save`)

Enabled by default. The UGC server only takes pending models with `ugc.queued = 1` (mysql 104 / sqlite 87), so a
server that turns the UGC server on with years of never-made models doesn't queue them all at once. `queued` is set by
`InsertNewUgcModel` and `UpdateUgcModelData` (a Brick By Brick save), by every reset (`ResetUgcModelProcessing`,
`ResetPropertyUgcModelProcessing`: the dashboard's Make again, `/reprocessproperty`), and for every model placed on a
property when the property is saved (`PropertyManagementComponent::Save` calls `QueuePropertyUgcModels`: finishing
building, placing, moving or picking up a model, a hand-off). Rows from before the column are 0. The UGC page counts
the waiting models that aren't queued apart. Turning it off makes every waiting model eligible again.

### Marking models for processing (for code that writes `ugc` rows)

* A new row needs nothing: `is_optimized` defaults to 0 (`InsertNewUgcModel` writes 0, its `process_after`, and
  `queued = 1`).
* When a model's LXFML changes, `UpdateUgcModelData` sets `is_optimized = 0, process_attempts = 0, process_error = '', queued = 1`
  in the same statement. Anything that writes `ugc.lxfml` another way must do the same, or call
  `ResetUgcModelProcessing(id, false)`.
* Deleting the row is enough when a model is deleted; its files are left until the storage cap removes them.
* The same holds for `ugc_modular_build` (`InsertUgcBuild` rows start at 0; `ResetModularBuildProcessing`).

## Threads and budgets

The main UGC thread owns the database, HTTP and RakNet. Each worker runs a separate COP2
process without a shell. A job writes into a private scratch folder. The worker checks the
report and files and stages downloads. Before publishing, the main thread transactionally
claims the exact saved blob, attempt and requested backend. Concurrent saves and deletes
invalidate checksums. Superseded output is discarded. Database and filesystem commits
are separate operations. If a host crashes between them, reprocess affected rows.

* `worker_threads=1` sets the concurrent job count. `cop2_threads=2` limits threads per job.
* `max_cpu_percent=25` budgets a share of total CPU. Windows uses per-process Job Objects
  and Linux samples child CPU time against the shared budget. Short bursts are possible.
  `worker_nice=10` sets Linux worker priority. Windows uses below-normal child priority.
* `max_memory_mb=0` disables the memory limit. A nonzero value gates estimated concurrent
  memory and divides the hard child budget by the worker count. Linux limits virtual
  address space, which can exceed resident memory substantially. Test this with the intended backend.
* `cop2_timeout_seconds=300` bounds each invocation. `max_attempts=3` bounds retries.
  Limits on model parts and ray count default to zero (no additional limit).
  See `max_model_bricks`, `cop2_max_rays`, `pause_hours` and `poll_batch`.
* `cop2_samples=64` sets icon samples per pixel. `cop2_super_emissive=1` enables the optional glow bake.
* The queue only considers saved or explicitly queued rows by default. Keep the worker
  disabled until the offline check passes. Use a fresh output directory for the first trial.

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

Files are sent from disk (mongoose streams them, with its own ETag) with `Cache-Control: no-cache`.

`UgcServer --make-model <file.lxfml or sd0> <folder> [options]` and `UgcServer --make-modular "1:4713+1:4714+1:4715"
<folder> [options]` make one item's files into a folder without a database, for trying settings; the options are
processing options over the settings (`cpu`, `gpu` or `auto`), and it prints the time, the CPU time and what made it.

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

Follow [the gameplay checklist](Cop2.md). The client generates its own collision. A successful
HTTP test only proves server delivery. Existing models without SD0 files and checksums need
reprocessing before the client can receive the optimized version.
