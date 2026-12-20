# COP2 setup

COP2 optimizes Brick-by-Brick models and renders inventory icons for models, cars, and rockets.
The server runs COP2 as a separate process. It passes a copy of the saved LXFML to COP2
and keeps the original for editing. The stock client builds collision locally.

## Install the worker

1. Build and configure the server as usual. Apply database migrations before starting
   the server. For an existing database, back it up and test the migration on a copy first.
2. Place a tracing-enabled COP2 build next to `UgcServer` or set `cop2_path` in
   `ugcconfig.ini`. Use `cop2.exe` on Windows and `cop2` on Linux. The worker must
   support `--icon-from-nif`, `--unlit`, `--preview`, and `--assembly`.
3. Set `client_location` in `sharedconfig.ini` to the unpacked client directory. Include any project patches
   so COP2 uses the same brick library, colors, database, and modular parts as players.
4. Give the server read access to the client and write access to a temporary directory
   and `ugc_output_dir`. For a first test, use a new output directory.

Run the smoke test from the server's runtime directory. Replace the example paths
with the paths to your checkout and client.

```sh
python /path/to/server/tests/dUgcTests/cop2_smoke.py /path/to/client/res/BrickModels/3littlebricks.lxfml
```

The test uses temporary files. It checks raw and compressed input, all three levels of
detail, the unlit mesh, icons, modular builds, checksums, and invalid input.

## Enable downloads

For a local test with an unmodified 1.10.64 client, use these settings.

| File | Setting |
| --- | --- |
| `masterconfig.ini` | `enable_ugc_server=1` |
| `sharedconfig.ini` | `ugc_manifest=1` and `ugc_manifest_models=1` |
| `ugcconfig.ini` | `listen_ip=127.0.0.1`, `port=2008`, and `client_path=/ugc` |

Update the matching entries in the client's `boot.cfg`. Keep the trailing commas.

```text
UGCUSE3DSERVICES=7:0,
UGCSERVERIP=0:127.0.0.1,
UGCSERVERPORT=1:2008,
UGCSERVERDIR=0:/ugc,
```

Start `MasterServer` from the server directory. Check `http://127.0.0.1:2008/status`
for the queue length and worker status. Restart the client after changing `boot.cfg`.

For remote clients, use an address they can reach. See [UGC Server](UgcServer.md)
for network settings, storage, worker limits, and dashboard controls.

### Running two servers locally

Use separate client copies, databases, output directories, and service ports. The stock
client always connects to UDP port 1001 for login. It ignores `AUTHSERVERPORT`.

If another server uses `127.0.0.1`, check that ports 1001 and 1002 are available on
`127.0.0.2`. Set `bind_ip=127.0.0.2` and `auth_server_port=1001` in the second
server's `authconfig.ini`. Set `AUTHSERVERIP=0:127.0.0.2,` in its client's `boot.cfg`.
This changes the login address only. If the client reports an outdated game, check
which server is listening on the login address.

## Test in game

1. Build and save a model on a property. The client shows a temporary mesh while
   COP2 processes the save. Check that the optimized mesh appears when the job finishes.
2. Pick up the model and check its inventory icon. Edit it, save again, and check
   that both the mesh and the icon update.
3. Visit the property with a second character who has never loaded the model.
   Walk into the model to check collision. Repeat after restarting the client.

A repeat visit can download the same NIF again. The client may overwrite the downloaded
file when it builds collision. See [Property mesh caching](Cop2-cache-investigation.md).

### Check the client cache

Run these commands from `tests/dUgcTests`, once after each visit. Use the same
blueprint ID and server log for both runs. The script only reads the cache.

```sh
python check_client_cache.py CLIENT OUTPUT_DIR BLUEPRINT_ID --log UGC_LOG > first.json
python check_client_cache.py CLIENT OUTPUT_DIR BLUEPRINT_ID --log UGC_LOG --previous first.json
```

`CLIENT` is the client directory and `OUTPUT_DIR` is the server's `ugc_output_dir`.
Exit code 1 means the cached mesh differs from the server mesh or the local collision
file is missing. Exit code 2 means the current files passed those checks but the
snapshots differ.

Check `new_downloads.responses_200` for repeat transfers even if the files match.
A null `new_downloads` means the logs could not be compared. Let the log flush and
keep other clients off the test property while measuring.

## Troubleshoot inventory changes

Set `inventory_trace=1` in `worldconfig.ini` and restart the worlds. Look for
`[inventory]` and `world-ready` in the world log. The `ms` field is Unix time in
milliseconds. Remove the setting and restart the worlds to stop tracing.

- **Equip failures.** Match the item ID in `equip-request` to its bag and slot.
  Check the lookup result and any subsequent `equip` decision. Loading a character's
  inventory also produces `add` entries. The server cannot see clicks that never
  reach the handler.
- **Incorrect icons.** Use `pickup` or `place-request` to match an item ID to a
  blueprint. Compare `icon-request` and `icon-manifest-sent` with the DDS download
  in the UGC server log. A cached icon may need no HTTP request.

## Update or disable processing

After changing COP2 or the client assets, reprocess existing models from the dashboard
or run `/reprocessproperty` on the property (GM level 8). To stop serving generated
assets, disable both manifest settings, restart the worlds, and disable the UGC
service. Keep the saved LXFML.

## Developer tests

Configure the build with `ENABLE_TESTING=ON`. Run the test executables from the build
directory. On Linux, prefix each executable with `./`.

```sh
dUgcTests
dDatabaseSqliteTests
dGameTests --gtest_filter="*Ugc*:*UGC*:*BrickByBrick*:*Modular*"
```
