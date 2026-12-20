"""Read-only check for a vanilla client's cached NIF and locally built collision."""
import argparse
import gzip
import hashlib
import json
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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client", type=Path)
    parser.add_argument("ugc_output_dir", type=Path)
    parser.add_argument("blueprint", type=int)
    parser.add_argument("--previous", type=Path)
    args = parser.parse_args()
    result = snapshot(args.client, args.ugc_output_dir, args.blueprint)
    if args.previous:
        before = json.loads(args.previous.read_text(encoding="utf-8-sig"))
        result["unchanged"] = all(before.get(k) == result.get(k)
                                  for k in ("blueprint", "server", "nif", "hkx"))
    print(json.dumps(result, indent=2))
    if not result["matches"] or not result["collision_file"]:
        raise SystemExit(1)
    if result.get("unchanged") is False:
        raise SystemExit(2)
