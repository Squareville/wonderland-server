"""Read-only check for a vanilla client's cached NIF and locally built collision."""
import argparse
import gzip
import hashlib
import json
import re
from pathlib import Path


def snapshot(client, output, blueprint):
    if blueprint <= 0:
        raise ValueError("Expected a positive blueprint id")
    bucket = blueprint % 1000
    served = output / "models" / str(bucket) / str(blueprint) / "model.nif.gz"
    reference = hashlib.sha256(gzip.decompress(served.read_bytes())).hexdigest()
    cache = client / "res" / "BrickModels" / "UserMade"
    result = {"blueprint": str(blueprint), "server": reference}
    for ext in ("nif", "hkx", "lxfml"):
        candidates = {cache / folder / (stem + "." + ext)
                      for folder in (str(bucket), f"{bucket:03d}")
                      for stem in (str(blueprint), f"{blueprint:020d}")}
        present = sorted(p for p in candidates if p.is_file())
        if len(present) > 1:
            raise ValueError(f"Ambiguous {ext} cache entries for {blueprint}")
        if not present:
            continue
        p = present[0]
        stat = p.stat()
        result[ext] = {"size": stat.st_size, "mtime_ns": stat.st_mtime_ns,
                       "sha256": hashlib.sha256(p.read_bytes()).hexdigest()}
    result["matches"] = result.get("nif", {}).get("sha256") == reference
    result["collision_file"] = result.get("hkx", {}).get("size", 0) > 0
    return result


def downloads(log, blueprint):
    pattern = re.compile(rb"Client download \S*/0*" + str(blueprint).encode()
                         + rb"\.nif\.sd0 -> (\d{3})\b", re.I)
    requests = ok = size = 0
    digest = hashlib.sha256()
    with log.open("rb") as stream:
        for line in stream:
            if not line.endswith(b"\n"):
                break
            size += len(line)
            digest.update(line)
            match = pattern.search(line)
            if match:
                requests += 1
                ok += match[1] == b"200"
    return {"requests": requests, "responses_200": ok, "bytes": size, "digest": digest.hexdigest()}


def delta(log, before, current):
    previous = before.get("downloads")
    if not previous or before["blueprint"] != current["blueprint"]:
        return None
    now = current["downloads"]
    if previous["bytes"] > now["bytes"]:
        return None
    prefix = hashlib.sha256()
    remaining = previous["bytes"]
    with log.open("rb") as stream:
        while remaining > 0:
            chunk = stream.read(min(remaining, 65536))
            if not chunk:
                return None
            prefix.update(chunk)
            remaining -= len(chunk)
    if prefix.hexdigest() != previous["digest"]:
        return None
    return {k: now[k] - previous[k] for k in ("requests", "responses_200")}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client", type=Path)
    parser.add_argument("ugc_output_dir", type=Path)
    parser.add_argument("blueprint", type=int)
    parser.add_argument("--previous", type=Path)
    parser.add_argument("--log", type=Path, help="UGC server log covering both visits")
    args = parser.parse_args()
    result = snapshot(args.client, args.ugc_output_dir, args.blueprint)
    if args.log:
        result["downloads"] = downloads(args.log, args.blueprint)
    if args.previous:
        before = json.loads(args.previous.read_text(encoding="utf-8-sig"))
        if args.log:
            result["new_downloads"] = delta(args.log, before, result)
        result["unchanged"] = all(before.get(k) == result.get(k)
                                  for k in ("blueprint", "server", "nif", "hkx"))
    print(json.dumps(result, indent=2))
    if not result["matches"] or not result["collision_file"]:
        raise SystemExit(1)
    if result.get("unchanged") is False:
        raise SystemExit(2)
