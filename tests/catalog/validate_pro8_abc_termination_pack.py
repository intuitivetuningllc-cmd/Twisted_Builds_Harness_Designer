#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Static schema, evidence and cumulative/sequential update preservation checks.

No application execution, Qt import, or active-library changes.
"""
import argparse
import json
import sys
from collections import Counter
from pathlib import Path

sys.dont_write_bytecode = True
from validate_pro8_bc_pack import (
    A, B, C, BASE_PACKS, CATALOG, EXPECTED, UPDATE, field_valid, identity,
    is_url, read_json,
)

PACK = CATALOG / "updates/te-pro8-abc-termination-2026-12.json"
HOUSINGS = [A, B, C]
CONTACTS = ["3-1447221-3", "3-1447221-4", "3-1447221-5"]
PLUG = "4-1437284-3"


def records(pack):
    return {identity(p): p for p in pack["catalogParts"]}


def assert_preserved(old, new):
    for key, val in old.items():
        if key == "sources":
            assert new[key][:len(val)] == val
        elif key == "details":
            assert all(new[key][k] == v for k, v in val.items())
        else:
            assert new[key] == val, (old["partNumber"], key)


def validate(schema_path):
    schema = read_json(schema_path)
    fields = {f["key"]: f for f in schema["fields"]}
    source_fields = {f["key"]: f for f in schema["sourceRecordFields"]}
    registry = {(t["category"], t["type"]): t for t in schema["types"]}
    baseline = {}
    for name in BASE_PACKS:
        for k, p in records(read_json(CATALOG / name)).items():
            assert k not in baseline
            baseline[k] = p
    earlier = records(read_json(UPDATE))
    pack = read_json(PACK)
    assert set(pack) == {"catalogPackVersion", "catalogParts"}
    assert pack["catalogPackVersion"] == "te-pro8-abc-termination-2026-12.1"
    incoming = records(pack)
    by_number = {p["partNumber"]: p for p in incoming.values()}
    assert len(pack["catalogParts"]) == len(incoming) == len(by_number) == 12
    assert set(by_number) == {*HOUSINGS, *CONTACTS, PLUG, *EXPECTED}
    assert len(baseline) == 151 and len(earlier) == 7

    def check_indexes(value, sources):
        if isinstance(value, dict):
            for k, v in value.items():
                if k.lower().endswith("sourceindex"):
                    assert type(v) is int and 0 <= v < len(sources), (k, v)
                else:
                    check_indexes(v, sources)
        elif isinstance(value, list):
            for v in value:
                check_indexes(v, sources)

    for p in incoming.values():
        t = registry[p["category"], p["type"]]
        assert p["schemaVersion"] == schema["version"] == 1
        assert p["manufacturer"] == "TE Connectivity"
        assert set(t["requiredKeys"]) <= p.keys() and not t["nativeArray"]
        for k, v in p.items():
            f = fields[k]
            assert not f["categories"] or p["category"] in f["categories"]
            field_valid(f, v)
        for s in p["sources"]:
            assert s["authority"] == "manufacturer" and is_url(s["url"])
            for k, v in s.items():
                field_valid(source_fields[k], v)
            assert all(is_url(u) for u in s.get("alternateUrls", []))
            assert set(s.get("fields", [])) <= set(fields)
        check_indexes(p, p["sources"])
        assert not {"native", "cavities", "physicalFaces"} & p.keys()
        if p["partNumber"] not in EXPECTED:
            rated = p["details"]["productSpecificationEvidence"]
            assert rated["listedExactPart"] == (p["partNumber"] != CONTACTS[2])
            assert (rated["generalConductorMinMm2"], rated["generalConductorMaxMm2"],
                    rated["generalInsulationMinMm"], rated["generalInsulationMaxMm"]) == (.5, 1.25, 1.6, 2.2)
            ref = p["sources"][rated["sourceIndex"]]
            assert (ref["documentNumber"], ref["revision"]) == ("108-78140", "A9")

    # Preserve the complete enriched old records (not just mate P/Ns) and A.
    before = baseline | earlier
    for k, p in incoming.items():
        if p["partNumber"] in HOUSINGS:
            assert_preserved(before[k], p)
            assert p["terminals"] == CONTACTS and p["plugs"] == [PLUG]
            assert not p.get("seals")
            detail = p["details"]
            evidence = detail["terminationAccessoryEvidence"]
            assert evidence["terminals"] == CONTACTS and evidence["cavityPlugs"] == [PLUG]
            s = p["sources"][evidence["sourceIndex"]]
            assert s["documentNumber"] == "411-78017" and s["revision"] == "O"
            assert set(s["applicableVariants"]) == {*HOUSINGS, *CONTACTS, PLUG}
            seal = detail["sealArrangement"]
            assert seal["addLoosePerWireSeal"] is False and seal["separatelyOrderableSeal"] == "Unknown"
            assert "Preassembled" in seal["arrangement"]
            assert p["sources"][seal["sourceIndex"]]["documentNumber"] == "2-1437285-3"
            wire = detail["housingWireEvidence"]
            if p["partNumber"] == B:
                assert wire["status"] == "Unknown" and "wireExamples" not in wire
                assert p["sources"][seal["referenceDrawingSourceIndex"]]["documentNumber"] == "1473416"
            else:
                first, second = wire["wireExamples"]
                assert first == {"wireType": "AVSS", "conductorMinMm2": .5, "conductorMaxMm2": .85,
                                 "insulationMinMm": 1.6, "insulationMaxMm": 1.9, "positions": "All"}
                assert second == {"wireType": "AVSS", "conductorAreaMm2": 1.25,
                                  "insulationMinMm": 2.0, "insulationMaxMm": 2.2,
                                  "manufacturerPositions": [1, 9, 10, 17, 18, 25, 26, 34]}
        elif p["partNumber"] in EXPECTED:
            assert p == earlier[k]  # including conflict, docs and key omission
        else:
            assert k not in before
            assert p["compatibleConnectors"] == HOUSINGS
            assert p["sources"][p["details"]["compatibilitySourceIndex"]]["documentNumber"] == "411-78017"
            assert not {"wireFrom", "wireTo", "insulationMinMm", "insulationMaxMm"} & p.keys()
            assert p["purchaseUnit"] == "each"

    expected_bands = [
        [(0.75, ["AVSSX", "AESSX"], 1.6, 1.9, True), (0.85, ["AVSS", "CAVS"], 1.6, 1.9, True),
         (1.0, ["ISO 19642-3 Thin Wall"], 1.9, 2.1, True), (1.25, ["AVSS", "CAVS"], 1.9, 2.2, False)],
        [(0.5, ["AVSS", "CAVS"], 1.6, 1.9, True)],
        [(0.3, ["AVSS 0.3"], 1.4, 1.7, True)],
    ]
    for pn, expected in zip(CONTACTS, expected_bands):
        p = by_number[pn]
        bands = p["details"]["contactApplicationBands"]
        assert [(b["conductorAreaMm2"], b["wireTypes"], b["insulationMinMm"], b["insulationMaxMm"],
                 b["minInclusive"]) for b in bands] == expected
        for b in bands:
            assert b["maxInclusive"] is True
            s = p["sources"][b["sourceIndex"]]
            assert (s["documentNumber"], s["revision"]) == (("114-78014", "A2") if pn == CONTACTS[2] else ("114-78011", "A1"))
        assert p["packageQuantity"] == 7000 and p["type"] == "contact"
        assert p["details"]["sourceDiscrepancy"]
    assert by_number[CONTACTS[2]]["details"]["productPageSummary"]["conductorMaxMm2"] == 0.35
    assert by_number[CONTACTS[2]]["details"]["productPageSummary"]["insulationRange"] == "Unknown"
    assert "sealed housing qualification Unknown" in by_number[CONTACTS[2]]["description"]
    p = by_number[PLUG]
    assert p["packageQuantity"] == 50000 and p["type"] == "cavity-plug"
    assert p["details"]["actualPlugDimensions"] == "Unknown" and "nominalDiameterMm" not in p
    disputed = by_number["6473423-1"]
    assert disputed["verification"] == "conflict" and "keyCode" not in disputed
    assert disputed["details"]["keyCodeEvidence"]["resolved"] == "Unknown"

    # Plain-record simulation; Qt additionally stamps packVersion during preview.
    assert Counter("replace" if k in baseline else "add" for k in incoming) == {"replace": 3, "add": 9}
    assert Counter("replace" if k in before else "add" for k in incoming) == {"replace": 8, "add": 4}
    fresh = baseline | incoming
    sequential = before | incoming
    assert fresh == sequential and len(fresh) == 160 and len(before) == 156
    assert all(fresh[k] == p for k, p in baseline.items() if k not in incoming)
    for housing in HOUSINGS:
        p = by_number[housing]
        for mate in p["compatibleMates"]:
            peer = next(r for r in fresh.values() if r["partNumber"] == mate["partNumber"] and r["manufacturer"] == mate["manufacturer"])
            assert any(m["partNumber"] == housing for m in peer["compatibleMates"])
    for category in ("contacts-seals-plugs", "connectors"):
        nums = Counter(p["partNumber"].casefold() for p in fresh.values() if p["category"] == category)
        assert all(nums[p["partNumber"].casefold()] == 1 for p in incoming.values() if p["category"] == category)
    assert json.loads(json.dumps(pack)) == pack
    print("PASS: strict JSON, schema v1 field/types/source URLs and nested indexes; 12 distinct identities")
    print("PASS: 12 reciprocal housing/accessory relationships; 6 conditional crimp bands; no flattened fit or loose seal")
    print("PASS: A and enriched B/C preservation including all 8 existing mates, 5 exact unchanged headers and key conflict")
    print("PASS: fresh 151 -> 160; sequential 151 -> 156 -> 160 equal, unrelated records preserved, no P/N collisions")
    print("Static checks only; Qt preview/apply/selector/CSV regression and actual import acceptance pending.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("schema", type=Path)
    validate(parser.parse_args().schema)
