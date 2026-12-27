# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the staged keypad records and optionally exercise native menu placement."""
import argparse
import csv
import json
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
catalog = root / 'resources/catalog'
manifest = json.loads((catalog / 'manifest.json').read_text(encoding='utf8'))
records = {}
for pack in manifest['packs']:
    path = root / 'resources' / pack['path'][2:]
    parts = json.loads(path.read_text(encoding='utf8'))['catalogParts']
    for part in parts:
        key = (part['category'], part['type'], part.get('manufacturer', '').lower(), part.get('partNumber', '').lower())
        if key in records:
            assert list(key) in pack['authorizedReplacements'], (path, key)
        records[key] = part

with (root / 'docs/Keypad15.csv').open(encoding='utf8') as f:
    rows = list(csv.DictReader(f))
assert len(rows) == 26
for version, order in [('Both', '1423'), ('B', '162534')]:
    slots = sorted((r['Wire-side row'], r['Wire-side column'], r['Pin']) for r in rows if r['Version'] == version)
    assert ''.join(x[2] for x in slots) == order

expected = {
    'amphenol': ('AT04-4P', 'AT06-4S', 'ATM04-6P', 'ATM06-6S'),
    'b': ('DT04-4P', 'DT06-4S', 'DTM04-6P', 'DTM06-6S'),
    'a': ('DT04-4P', 'DT06-4S', '39-01-3069', '39-01-2065'),
}
functions = {4: ['CAN Low', 'CAN High', 'Battery negative', 'Battery positive 12–24 V'],
             6: ['+5 V', 'IN0', 'IN1', 'IN2', 'IN3', 'Ground']}
colors = {'Blue': 'BLU', 'White': 'WHT', 'Black': 'BLK', 'Red': 'RED',
          'Yellow': 'YEL', 'Grey': 'GRY', 'Green': 'GRN'}
found = set()
for variant, (c, cm, i, im) in expected.items():
    path = root / f'resources/device-library/ecumaster.keypad15-{variant}.json'
    device = json.loads(path.read_text(encoding='utf8'))
    assert device['schemaVersion'] == 2
    assert 'Never apply battery voltage' in device['installationWarning']
    assert 'buttons 3 and 8' in device['orientationNote']
    assert 'PKP3500' in device['aliases']
    for conn, pn, mate, count in zip(device['connectors'], [c, i], [cm, im], [4, 6]):
        maker = conn['housing']['manufacturer'].lower()
        assert conn['housing']['partNumber'] == pn
        assert conn['matePartNumber'] == mate
        assert len(conn['pins']) == count
        ref = [r for r in rows if r['Keypad'] == pn]
        assert len(ref) == count
        assert [pin['position'] for pin in conn['pins']] == list(range(1, count + 1))
        assert [pin['label'] for pin in conn['pins']] == [str(n) for n in range(1, count + 1)]
        assert [pin['baseFunction'] for pin in conn['pins']] == functions[count]
        assert [pin['wireColor'] for pin in conn['pins']] == [colors[r['Color']] for r in ref]
        for part_number, mating in [(pn, mate), (mate, pn)]:
            part = records[('connectors', 'connector', maker, part_number.lower())]
            found.add((maker, part_number))
            assert part['cavities'] == [str(n) for n in range(1, count + 1)]
            assert any(m['partNumber'] == mating for m in part['compatibleMates'])
            assert 'PKP3500' in part['applicationAliases']
            assert 'applicationPinout' not in part.get('details', {})
            assert part['physicalFaces']
        positions = sorted(conn['deviceFace']['positions'], key=lambda p: (p['y'], p['x']))
        assert ''.join(p['label'] for p in positions) == ('456123' if pn == '39-01-3069'
                                                         else '1423' if count == 4 else '162534')
assert len(found) == 10
assert len(records) == 2048  # CatalogReview1.50 adds eight hardware reference identities.
print('Keypad 15 catalog, device, orientation and identity checks passed')

parser = argparse.ArgumentParser()
parser.add_argument('--native', type=Path, help='Path to the built tst_review142 executable')
args = parser.parse_args()
if args.native:
    subprocess.run([str(args.native.resolve()), 'keypadNativePlacement'], check=True)
    print('Native keypad menu placement and catalog search checks passed')
