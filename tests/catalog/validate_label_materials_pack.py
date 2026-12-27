# SPDX-License-Identifier: GPL-3.0-or-later
"""Static schema/identity and exact source-value checks; no live profile access."""
import sys
from pathlib import Path
sys.dont_write_bytecode = True
from validate_pro8_bc_pack import BASE_PACKS, CATALOG, identity, field_valid, read_json

def validate(schema_path):
    s = read_json(schema_path)
    fields = {f["key"]: f for f in s["fields"]}
    sources = {f["key"]: f for f in s["sourceRecordFields"]}
    types = {(t["category"], t["type"]): t for t in s["types"]}
    prior = {}
    for name in (*BASE_PACKS, "updates/te-pro8-abc-termination-2026-12.json"):
        for r in read_json(CATALOG / name)["catalogParts"]:
            prior[identity(r)] = r
    pack = read_json(CATALOG / "updates/label-materials-2026-12.json")
    assert len(prior) == 160 and pack["catalogPackVersion"] == "label-materials-2026-12.1"
    rows = pack["catalogParts"]
    assert len(rows) == len({identity(r) for r in rows}) == 14
    assert not set(prior) & {identity(r) for r in rows}
    for r in rows:
        assert set(types[r["category"], r["type"]]["requiredKeys"]) <= r.keys()
        for k, v in r.items():
            field_valid(fields[k], v)
            assert not fields[k]["categories"] or r["category"] in fields[k]["categories"]
        for source in r["sources"]:
            for k, v in source.items():
                field_valid(sources[k], v)
    by = {r["partNumber"]:r for r in rows}
    for width, white, yellow, limits in ((6,"18051","18052",(1.18,2.33)),(9,"18053","18054",(1.73,3.73)),(12,"18055","18056",(2.97,5.13)),(19,"18057","18058",(4.64,8.70)),(24,"1805443","1805444",None)):
        for pn,color in ((white,"White"),(yellow,"Yellow")):
            r=by[pn]
            assert r["manufacturer"]=="DYMO" and r["widthMm"]==width and r["color"]==color
            assert not {"expandedMm","recoveredMm","wallMm","printableWidthMm"} & r.keys()
            assert (r.get("applicationMinMm"), r.get("applicationMaxMm")) == (limits or (None,None))
            if width==24: assert "printers" not in r and "serviceMaxC" not in r and r["lengthMm"]==1500
    for pn,expanded,recovered,form in (("NB15964001",6.35,3.17,"spool"),("NB16104001",9.5,4.74,"spool"),("NB15944001",12.7,6.35,"spool"),("NB16112001",9.5,4.74,"stick")):
        r=by[pn]
        assert (r["expandedMm"],r["recoveredMm"],r["optical"],r["details"]["packagingMethod"]) == (expanded,recovered,"clear",form)
        assert r["axialChange"] == -10 and r["details"]["selectionRule"] == "largest-snug"
        assert len(r["details"]["manufacturerSuppliedCutToleranceBandsMm"])==7
    print("PASS: 14 new exact source-backed records, 160 prior records unchanged; schema, DYMO ranges/unknowns, RT-375 bounds and form verified.")
if __name__=="__main__":
    validate(Path(sys.argv[1]))
