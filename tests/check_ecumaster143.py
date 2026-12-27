# SPDX-License-Identifier: GPL-3.0-or-later
"""Independent checks of the module references and harness-side contacts."""
import csv
import json
from pathlib import Path

root = Path(__file__).resolve().parents[1]
def read(path):
    return (root / path).read_text(encoding="utf-8")

name = "ecumaster-modules-1-43.json"
pack = json.loads(read("resources/catalog/updates/" + name))
loader = read("src/app/LibraryStore.cpp")
assert name in read("resources/catalog/manifest.json") and "manifestEntries" in loader
assert pack["catalogPackVersion"] == "ecumaster-modules-1-43.1"
assert "CONFIGURE_DEPENDS" in read("src/core/CMakeLists.txt")
parts = pack["catalogParts"]
index = {(p["manufacturer"], p["partNumber"]): p for p in parts}
assert len(index) == len(parts) == 12
usb = "VBUS|D−|D+|GND"
expected = {
    "H24": ("Signal GND|Input 1|Input 3|H-Bridge 1 A|H-Bridge 1 B|H-Bridge 2 A|H-Bridge 2 B|VBat|"
            "Power GND|Input 2|Input 4|H-Bridge 1 A|H-Bridge 1 B|H-Bridge 2 A|H-Bridge 2 B|VBat|"
            "Power GND|Signal GND|Sensor +5 V|Unassigned|Unassigned|CAN Low|CAN High|VBat"),
    "C4": "Ground|CAN H|CAN L|Switched +12 V",
    "T12": ("Sensor #1 +|Ground − shared 1/2|Sensor #2 +|Sensor #3 +|Ground − shared 3/4|Sensor #4 +|"
            "Sensor #5 +|Ground − shared 5/6|Sensor #6 +|Sensor #7 +|Ground − shared 7/8|Sensor #8 +"),
    "C9": "+5 V output|CAN Low|GND|Unassigned|Unassigned|GND|CAN High|Unassigned|+5 V output",
    "U4": usb,
}
rows = list(csv.DictReader(read("docs/ECUMaster143.csv").splitlines()))
assert len(rows) == 57
visited = set()
for key, count in [("dual-h-bridge", 1), ("egt8", 3), ("usb-to-can", 2)]:
    file = "ecumaster." + key + ".json"
    assert (root / "resources/device-library" / file).is_file()
    device = json.loads(read("resources/device-library/" + file))
    assert len(device["connectors"]) == count
    for port in device["connectors"]:
        n = port["positionCount"]
        functions = expected[port["role"] + str(n)].split("|")
        labels = [f"{r}{k}" for r in "ABC" for k in range(1, 9)] if n == 24 else list(map(str, range(1, n+1)))
        h = port["housing"]
        part = index[h["manufacturer"], h["partNumber"]]
        mate = part["compatibleMates"][0]
        other = index[mate["manufacturer"], mate["partNumber"]]
        assert {part["contacts"], other["contacts"]} == {"male", "female"}
        for a, b in ((part, other), (other, part)):
            visited.add(a["partNumber"])
            rel, = a["compatibleMates"]
            assert all(rel[k] == b[k] for k in ("manufacturer", "partNumber"))
            assert a["sources"][rel["sourceIndex"]]["url"].startswith("https://")
            assert a["cavityCount"] == len(functions) == n and a["cavities"] == labels
            pins = a["details"]["applicationPinout"]
            assert [str(p["position"]) for p in pins] == labels
            assert [p["function"] for p in pins] == functions
            assert a["details"]["deviceId"] == device["id"]
        mapping = [r for r in rows if r["Device reference"] == part["partNumber"]]
        assert [r["Pin on both ends"] for r in mapping] == labels
        assert [r["Base function"] for r in mapping] == functions
        assert {r["Cable mate"] for r in mapping} == {other["partNumber"]}
        assert [p["position"] for p in port["pins"]] == list(range(1, n+1))
        assert [p["label"] for p in port["pins"]] == labels
        assert [p["baseFunction"] for p in port["pins"]] == functions
        if n == 24:
            assert other["partNumber"] == "211PC249S8053"
            assert [p["position"] for p in pins if p["contactWidthMm"] == 2.8] == ["A1","A8","B1","B8","C1","C8"]
        if n == 9:
            for x, y in zip(part["physicalFaces"][0]["cavities"], other["physicalFaces"][0]["cavities"]):
                assert x["label"] == y["label"] and x["x"] + y["x"] == 1 and x["y"] == y["y"]
assert len(visited) == 12 and "WHPS4CONN" in visited
assert sum(n.startswith("TB-REF-") for n in visited)==10
print("PASS • 3 devices, 6 reciprocal pairs, 57 assignments on both ends")
