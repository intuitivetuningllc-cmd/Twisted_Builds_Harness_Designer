# 1.42 • ECUMaster 15-position rotary keyboard
The photographed unit has Amphenol Sine Systems AT04-4P and ATM04-6P. Select the Amphenol definition for this unit. Matching harness plugs are AT06-4S and ATM06-6S. The photos verify housing markings only. The standard wiring table still requires verification against the physical unit. The separate keypad15-amphenol-1-42.json pack adds these four exact housings. Check existing stock for duplicates when rebasing onto a newer local release. Import the catalog packs through offline review, never the device JSON or reference CSV.

Search for ECUMaster 15 rotary. Match the installed housings before selecting a variant. The catalog reuses base TE parts and adds two Molex housings. Functions belong to the keypad application only. Existing user profiles and generic wiring remain unchanged.

| Position | 4-way CAN and power | 6-way input A or B |
|---|---|---|
| 1 | Blue CAN L | Red +5 V |
| 2 | White CAN H | Yellow IN0 |
| 3 | Black battery negative | Blue IN1 |
| 4 | Red VBAT 12–24 V | Grey IN2 |
| 5 | | Green IN3 |
| 6 | | Black GND |

Read the keypad wire side with latch up. The four-way rows from top are 1/4 and 2/3. Sealed B rows are 1/6, 2/5 and 3/4. Use molded numbers for Molex A and the harness mates. Never apply battery voltage to the six-way +5 V circuit. The supplied drawing warns about alternative wiring. The four-way table typo “Back” is corrected by its black ground callout.

- [ECUMaster drawing](https://cdn.shopify.com/s/files/1/2198/3111/files/15-Pos_Drawings_1.pdf?v=1747320958) supplies pin numbers, colors and sealed wire views. The source date in the device records is the PDF creation date. No printed revision is stated.
- [Blink Marine manual, page 3](https://blinkmarine.com/wp-content/uploads/2026/11/PKP3500-MT_J1939_1M_UM_REV1.2.pdf#page=3) supplies housing options. DT04-4P mates to DT06-4S. DTM04-6P mates to DTM06-6S. Amphenol AT04-4P/AT06-4S and ATM04-6P/ATM06-6S are documented alternatives. Select matched families. Conflicting B terminal and wedge references are excluded.
- [Version A and B datasheet](https://blinkmarine.com/wp-content/uploads/2026/04/PKP_3500_SI_MT_Series_Datasheet_REV3.pdf#page=2) identifies A as [39-01-3069](https://www.molex.com/en-us/products/part-detail/0039013069), mating [39-01-2065](https://www.molex.com/en-us/products/part-detail/0039012065). [ECUMaster USA](https://ecumasterusa.com/collections/engine-management-accessories/products/15-postion-can-keyboard-w-rotary-switches) lists a six-position Molex connector.

Run python tests/check_keypad15.py from the source root. On a clean development profile verify the ten housing lookups, preserved user aliases and existing pinouts. Check the installed profile update separately. Importing keypad15-1-42.json alone adds only the two Molex records. The CSV is a reference. Device JSON uses the separate device resource reader. No new preset placement UI is included.
