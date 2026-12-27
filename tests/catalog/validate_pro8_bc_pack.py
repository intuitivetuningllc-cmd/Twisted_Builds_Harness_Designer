#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline static check against a previously generated application schema.

Does not run an application, install a pack, or modify a library. The Qt
preview/apply/CSV round-trip regression lives in tst_catalogcsv.cpp.
"""

import argparse
import json
import math
from collections import Counter
from pathlib import Path
from urllib.parse import urlparse


ROOT = Path(__file__).resolve().parents[2]
CATALOG = ROOT / "resources/catalog"
UPDATE = CATALOG / "updates/te-pro8-bc-mates-2026-12.json"
BASE_PACKS = (
    "nomex-2026-12.json", "te-components-2026-12.json",
    "te-connectors-2026-12.json", "tesa-tape-2026-12.json",
    "hardware-2026-12.json", "reviewed-starter-2026-12.json",
)
B, C, A = "1473416-1", "4-1437290-0", "4-1437290-1"
EXPECTED = {
    "6473423-1": (B, 26, None, "Upper", "Right angle"),
    "6473418-2": (B, 26, "3", "Upper", "Vertical"),
    "6437288-1": (C, 34, "1", "Upper", "Right angle"),
    "2-6437285-5": (C, 34, "1", "Lower", "Right angle"),
    "2-6447232-3": (C, 34, "1", "Upper", "Vertical"),
}


def read_json(path):
    def unique(pairs):
        result = {}
        for key, value in pairs:
            assert key not in result, (path, key)
            result[key] = value
        return result
    return json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=unique)


def identity(part):
    return (part["category"], part["type"], part["manufacturer"].strip().casefold(),
            part["partNumber"].strip().casefold())


def is_url(value):
    if not isinstance(value, str) or not value or any(c.isspace() for c in value):
        return False
    url = urlparse(value)
    return url.scheme in ("http", "https") and bool(url.hostname) and url.username is None


def field_valid(definition, value):
    kind = definition["type"]
    checks = {
        "string": lambda x: isinstance(x, str) and bool(x),
        "integer": lambda x: type(x) is int,
        "number": lambda x: type(x) in (int, float) and math.isfinite(x),
        "boolean": lambda x: type(x) is bool,
        "array": lambda x: isinstance(x, list),
        "object": lambda x: isinstance(x, dict),
        "http-or-https-url": is_url,
    }
    assert kind in checks and checks[kind](value), (definition["key"], value)
    if definition["allowedValues"]:
        assert value in definition["allowedValues"], (definition["key"], value)


def validate(schema_path):
    schema = read_json(schema_path)
    fields = {field["key"]: field for field in schema["fields"]}
    sources = {field["key"]: field for field in schema["sourceRecordFields"]}
    registry = {(t["category"], t["type"]): t for t in schema["types"]}
    baseline = {}
    versions = set()
    for pack_name in BASE_PACKS:
        pack = read_json(CATALOG / pack_name)
        versions.add(pack["catalogPackVersion"])
        for part in pack["catalogParts"]:
            k = identity(part)
            assert k not in baseline, k
            baseline[k] = part
    assert len(baseline) == 151
    pack = read_json(UPDATE)
    assert set(pack) == {"catalogPackVersion", "catalogParts"}
    assert pack["catalogPackVersion"] not in versions
    assert pack["catalogPackVersion"] == "te-pro8-bc-mates-2026-12.1"
    parts = pack["catalogParts"]
    assert len(parts) == len({identity(p) for p in parts}) == 7
    by_number = {p["partNumber"]: p for p in parts}
    assert set(by_number) == {B, C, *EXPECTED}

    for p in parts:
        part = p["partNumber"]
        assert p["schemaVersion"] == schema["version"] == 1
        assert p["category"] == "connectors" and p["manufacturer"] == "TE Connectivity"
        t = registry[(p["category"], p["type"])]
        assert set(t["requiredKeys"]) <= p.keys() and not t["nativeArray"]
        for k, value in p.items():
            field = fields[k]
            assert not field["categories"] or p["category"] in field["categories"]
            field_valid(field, value)
        assert "cavities" not in p and "physicalFaces" not in p and "native" not in p
        assert 1 <= p["cavityCount"] <= 999
        assert p["sources"]
        for s in p["sources"]:
            assert s["authority"] == "manufacturer" and is_url(s["url"])
            for k, value in s.items():
                field_valid(sources[k], value)
            assert all(is_url(url) for url in s.get("alternateUrls", []))
            assert set(s.get("fields", [])) <= set(fields)
        for m in p["compatibleMates"]:
            assert m["manufacturer"] == "TE Connectivity"
            assert type(m["sourceIndex"]) is int and 0 <= m["sourceIndex"] < len(p["sources"])
            peer = by_number[m["partNumber"]]
            assert m["kind"] == peer["type"] and p["cavityCount"] == peer["cavityCount"]
            assert not (p["type"] == peer["type"])
            assert any(back["partNumber"] == part for back in peer["compatibleMates"])
        if part in (B, C):
            old = baseline[identity(p)]
            for k, value in old.items():
                if k == "sources":
                    assert p[k][:len(value)] == value
                elif k == "details":
                    assert all(p[k][dk] == dv for dk, dv in value.items())
                else:
                    assert p[k] == value, (part, k)
            assert {m["partNumber"] for m in p["compatibleMates"]} == {
                pn for pn, spec in EXPECTED.items() if spec[0] == part}
            for compound in p["details"]["compoundHeaderEvidence"]:
                assert compound["housingPositions"] + compound["otherPositions"] == compound["totalPositions"] == 60
                assert compound["housingPositions"] == p["cavityCount"]
                assert compound["partNumber"] not in by_number
                for key in ("sourceIndex", "drawingSourceIndex", "productSourceIndex"):
                    assert type(compound[key]) is int and 0 <= compound[key] < len(p["sources"])
            legacy = p["details"]["drawingEraMateEvidence"]
            assert 0 <= legacy["sourceIndex"] < len(p["sources"])
            assert not set(legacy["partNumbers"]) & by_number.keys()
        else:
            housing, count, key, lock, orientation = EXPECTED[part]
            assert identity(p) not in baseline and p["type"] == "header" and p["contacts"] == "male"
            assert p["cavityCount"] == count and p.get("keyCode") == key
            assert p["details"]["rowCount"] == 4 and p["details"]["pcbMountOrientation"] == orientation
            assert p["details"]["lockingVariant"] == lock and len(p["compatibleMates"]) == 1
            assert p["compatibleMates"][0]["partNumber"] == housing
            assert p["verification"] == ("conflict" if key is None else "source-backed")
    disputed = by_number["6473423-1"]
    assert "keyCode" not in disputed and disputed["details"]["keyCodeEvidence"]["resolved"] == "Unknown"
    assert disputed["details"]["keyCodeEvidence"]["matchingTable"] == "3"
    assert disputed["details"]["keyCodeEvidence"]["productPage"] == "4"
    changes = Counter("conflict" if identity(p) in baseline else "add" for p in parts)
    assert changes == {"conflict": 2, "add": 5}
    merged = baseline | {identity(p): p for p in parts}
    assert len(merged) == 156
    assert all(merged[k] == v for k, v in baseline.items() if v["partNumber"] not in (B, C))
    # The shared connector/header selector is P/N-keyed. Check these new exact
    # records against the full existing professional connector catalog.
    numbers = Counter(p["partNumber"].strip().casefold() for p in merged.values()
                      if p["category"] == "connectors")
    assert all(numbers[pn.casefold()] == 1 for pn in by_number)
    assert A not in by_number
    assert json.loads(json.dumps(pack)) == pack
    print("PASS: schema v1 field types/tokens/URLs, strict JSON, source indexes; 7 distinct identities")
    print("PASS: 5 reciprocal single-header relationships; exact counts, locking/orientation; key conflict retained")
    print("PASS: 2 expected existing-record conflicts and 5 new records; simulated 151 -> 156, A and all unrelated records unchanged")
    print("PASS: no shared selector identity collisions, compound/legacy evidence excluded from simple mates, no invented cavity maps")
    print("Static checks only; actual Qt preview/apply/CSV round-trip requires the normal test build.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("schema", type=Path, help="Existing app-generated master-schema.json (e.g. from accepted 1.11)")
    validate(parser.parse_args().schema)
