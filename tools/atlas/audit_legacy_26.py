#!/usr/bin/env python3
"""Optional, local-only check of the pinned legacy archive. Never an Atlas 4 importer."""
import argparse
import hashlib
import json
import tempfile
import zipfile
from collections import Counter
from pathlib import Path

import compile_atlas_runtime as legacy


ROOT = Path(__file__).resolve().parents[2]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def audit(archive):
    manifest = json.loads((ROOT / "tools/atlas/atlas_v2_6_runtime_manifest.json").read_text())
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    require(digest == legacy.EXPECTED_SHA256 == manifest["source_archive_sha256"],
            "legacy archive SHA-256 mismatch")
    with zipfile.ZipFile(archive) as source:
        root = "seqtrak_pattern_atlas_csv_v2_6/"
        schema, = legacy.rows(source, root, "core/schema_version.csv")
        require(schema["schema_version"] == manifest["atlas_schema_version"] == "2.6.0",
                "legacy schema mismatch")
        recipes = manifest["recipes"]
        require([r["runtime_recipe_id"] for r in recipes] == list(range(6, 12)),
                "legacy recipe ID drift")
        ids = {s["pattern_id"] for r in recipes for s in r["slots"]}
        require(len(ids) == 18, "legacy variant count drift")
        events = [e for e in legacy.rows(source, root, "core/pattern_events.csv")
                  if e["pattern_id"] in ids]
        counts = Counter(e["track_id"] for e in events)
        dx = {(e["pattern_id"], e["step_index"]) for e in events if e["track_id"] == "DX"}
        b = {(e["pattern_id"], e["step_index"]) for e in events if e["track_id"] == "SYNTH2"}
    require(len(events) == sum(r["source_event_count"] for r in recipes),
            "unaccounted source events")
    total = sum(r["runtime_event_count"] for r in recipes)
    require(total + counts["SAMPLER"] == len(events), "unexpected merged or discarded events")

    # Never write generated tables into the source checkout.
    (ROOT / "build").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as scratch:
        outputs = []
        for run in ("one", "two"):
            dest = Path(scratch) / run
            stats = legacy.compile_all(archive, dest)
            full = dict(source_archive_sha256=digest, atlas_schema_version=schema["schema_version"],
                        **stats)
            require(full == manifest, "legacy manifest drift")
            outputs.append({f.name: f.read_bytes() for f in dest.iterdir()})
        require(outputs[0] == outputs[1] and len(outputs[0]) == 8, "legacy build drift")
        for name, content in outputs[0].items():
            require(content == (ROOT / "src/generated" / name).read_bytes(),
                    f"legacy table drift: {name}")
    print(f"PASS legacy {schema['schema_version']} sha256={digest} 2 runs, 8 headers + manifest")
    print(f"source={len(events)} runtime={total} DX/B shared cells={len(dx & b)} "
          f"by_track={json.dumps(counts, sort_keys=True)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("legacy_zip", type=Path)
    try:
        audit(parser.parse_args().legacy_zip)
    except (ValueError, OSError, zipfile.BadZipFile) as err:
        parser.error(str(err))
