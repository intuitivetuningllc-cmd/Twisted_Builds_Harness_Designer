# SPDX-License-Identifier: GPL-3.0-or-later
import csv
import json
from pathlib import Path

root = Path(__file__).resolve().parents[1]
parts = json.loads((root/'resources/catalog/updates/keypad15-1-42.json').read_text(encoding='utf8'))['catalogParts']
assert len(parts) == 2
assert {p['partNumber'] for p in parts} == {'39-01-3069','39-01-2065'}
for p in parts:
    assert p['cavities'] == list('123456')
    assert p['compatibleMates'][0]['partNumber'] == next(x['partNumber'] for x in parts if x != p)
with (root/'docs/Keypad15.csv').open(encoding='utf8') as f:
    rows = list(csv.DictReader(f))
assert len(rows) == 26
for v, pn in [('A','39-01-3069'),('B','DTM04-6P')]:
    path = root/f'resources/device-library/ecumaster.keypad15-{v.lower()}.json'
    doc = json.loads(path.read_text(encoding='utf8'))
    assert path.name in (root/'src/core/CMakeLists.txt').read_text(encoding='utf8')
    assert [c['housing']['partNumber'] for c in doc['connectors']] == ['DT04-4P',pn]
    for c in doc['connectors']:
        ref = [r for r in rows if r['Keypad']==c['housing']['partNumber']]
        assert len(ref) == c['positionCount'] == (4 if c['role']=='C' else 6)
        assert [p['position'] for p in c['pins']] == list(range(1,len(ref)+1))
        assert [p['baseFunction'] for p in c['pins']] == [r['Base function'] for r in ref]
        assert [r['Color'] for r in ref] == (['Blue','White','Black','Red'] if len(ref)==4 else ['Red','Yellow','Blue','Grey','Green','Black'])
for version, order in [('Both','1423'),('B','162534')]:
    slots = sorted((r['Wire-side row'],r['Wire-side column'],r['Pin']) for r in rows if r['Version']==version)
    assert ''.join(x[2] for x in slots)==order
amp = json.loads((root/'resources/catalog/updates/keypad15-amphenol-1-42.json').read_text(encoding='utf8'))
device = json.loads((root/'resources/device-library/ecumaster.keypad15-amphenol.json').read_text(encoding='utf8'))
by_pn = {p['partNumber']:p for p in amp['catalogParts']}
assert set(by_pn) == {'AT04-4P','AT06-4S','ATM04-6P','ATM06-6S'}
for c, pn, mate, count in zip(device['connectors'], ['AT04-4P','ATM04-6P'], ['AT06-4S','ATM06-6S'], [4,6], strict=True):
    assert c['housing']['partNumber'] == pn
    assert by_pn[pn]['compatibleMates'][0]['partNumber'] == mate
    assert by_pn[mate]['compatibleMates'][0]['partNumber'] == pn
    entries = [r for r in rows if r['Keypad']==pn]
    assert len(entries)==count==len(c['pins'])
    assert by_pn[pn]['details']['keypadWireSideRows']==[[i,count+1-i] for i in range(1,count//2+1)]
    for pin, row, detail in zip(c['pins'],entries,by_pn[pn]['details']['applicationPinout'],strict=True):
        assert pin['position']==int(row['Pin'])==detail['position']
        assert pin['baseFunction']==row['Base function']==detail['function']
        assert row['Color']==detail['color']
print('Keypad 15 tests passed')
