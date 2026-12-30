# Twin Bolt

A desk stand for the **original soldered Flash Bee** in gokux’s yellow case. The two lightning bolts keep the Bee from tipping forward. The case rests on its lower sloping edges, with the screen tilted back 22° and the bottom switch and right USB port accessible. The deeper 30 mm solderless case needs a different cradle.

| Prusa XL · yellow bolts throughout | Single extruder · yellow faces with a dark rim |
| --- | --- |
| ![The Bee between two yellow lightning bolts](views/xl.jpg) | ![The same stand with dark edges around the yellow faces](views/faces.jpg) |
| [Open the XL project](exports/flash-bee-twin-bolt-xl.3mf) · one print | [Dark stand](exports/flash-bee-twin-bolt_dark.core1.stl) + [yellow pair](exports/flash-bee-twin-bolt_faces.core1.stl) · two prints |
| 3 h 41 min · 63.72 g | 2 h 20 min · 43.00 g |

[Rotate the stand offline](views/rotate.html) to compare the versions, hide the Bee, or select **Add-on faces** and **Separate faces** to see the sockets. Download the HTML file and open it locally if your repository viewer shows the source.

## Check the fit first

Print the [small gauge](exports/flash-bee-twin-bolt_fit_test.core1.stl) at 100% on the printer you plan to use. This is a new design. The dimensions have been checked in CAD and the files have been sliced, but the fit has yet to be tested on the handheld.

1. Set the U on the desk with its opening toward you. Hold the Bee upright, screen toward you and back against the taller rear wall. Keep holding it throughout the test.
2. Lower the Bee gently. Both sloped edges should seat together, the front should clear the two short stops, and the switch should move freely over the opening. Stop if it binds.

| Opening toward you | Both lower edges seated |
| --- | --- |
| ![The gauge with the two taller posts at the rear](views/gauge-empty.jpg) | ![Close-up of the case resting in the gauge with the switch clear](views/gauge-seated.jpg) |

The gauge checks the 22 mm front-to-back gap and lower contact planes. It omits the full stand’s tilt, cable guide and faceplate sockets.

## Print and assemble

**Prusa XL.** Open the [3MF](exports/flash-bee-twin-bolt-xl.3mf) as a project in PrusaSlicer to retain the three aligned volumes and the printer settings. Put dark PETG on **Tool 1** and yellow PETG on **Tool 2**. Tools 3–5 are unused. Both yellow bolts grow directly from the dark deck. Lift off the finished stand and discard the separate wipe tower. No assembly is needed.

**Single extruder.** Print the [socketed dark stand](exports/flash-bee-twin-bolt_dark.core1.stl) upright, then print [both yellow faces](exports/flash-bee-twin-bolt_faces.core1.stl) with the flat sides on the bed and the pegs up. Both files are already oriented.

1. Turn the yellow pieces over so the bed finish faces out and the narrow tips point down. The left piece on the bed fits the right bolt when viewed from the front.
2. Dry-fit the two diamond pegs on each face. Both faces should sit flat with an even dark border. The pegs locate the parts and are intended to slide in freely.
3. With the Bee out of the stand, use a small dot of cyanoacrylate on the back of each face near each peg. Hold the faces flush and let the glue cure before docking the Bee.

| Align the pegs | Check the dark border |
| --- | --- |
| ![Exploded view of yellow plates and diamond sockets](views/attachment.jpg) | ![Both yellow faces fitted to the dark stand](views/installed.jpg) |

**Using the stand.** Slide the Bee in from above, parallel to the two rear rests. For charging, connect USB at the right and drop a slack loop of cable into the open rear guide. The guide accepts jackets up to 6 mm in diameter. Lift the cable out before removing the Bee.

## Sliced files and estimates

All parts print at 100% in the supplied orientation, with a 0.4 mm nozzle, 0.20 mm layers, no supports and no brim. Use the binary G-code only with the matching printer, nozzle and material. For a different setup, slice the 3MF or STLs with your own profile.

| Print | Prusa XL · 5 heads | Prusa Core One+ |
| --- | --- | --- |
| Fit gauge | [9 min 50 s · 1.79 g · Tool 1](exports/flash-bee-twin-bolt_fit_test.xl.bgcode) | [9 min 13 s · 1.70 g](exports/flash-bee-twin-bolt_fit_test.core1.bgcode) |
| Complete two-color stand | [3 h 40 min 36 s · 63.72 g](exports/flash-bee-twin-bolt-xl.bgcode) | — |
| Dark stand with sockets | — | [2 h 10 min 58 s · 40.36 g](exports/flash-bee-twin-bolt_dark.core1.bgcode) |
| Yellow faces, pair | — | [8 min 48 s · 2.64 g](exports/flash-bee-twin-bolt_faces.core1.bgcode) |
| Optional [plain stand without sockets](exports/flash-bee-twin-bolt_stand.core1.stl) | — | [2 h 9 min 10 s · 40.14 g](exports/flash-bee-twin-bolt_stand.core1.bgcode) |

PrusaSlicer 2.9.8 estimates exclude the gauge from stand totals. The XL job uses 44.93 g dark and 18.79 g yellow. Its total includes 22.27 g for the wipe tower across 273 tool changes.

- **XL** uses `My XL` HF0.4, `0.20mm STRUCTURAL @XLIS 0.4` and `Overture PETG 240C`. Build volume is 360 × 360 × 360 mm.
- **Core One+** uses HF0.4, `0.20mm STRUCTURAL @COREONE 0.4` and `Elegoo Rapid PETG @COREONE HF0.4`. Build volume is 250 × 220 × 270 mm.
- **Stand dimensions** are 110.5 × 93.6 × 74.4 mm including the bolt tips. The deck occupies 79.2 × 93.6 mm. The pair of faces prints in 82.2 × 71.1 × 3.4 mm and the gauge in 36.9 × 25.6 × 12.6 mm.

## Geometry and verification

The 20.7 mm case depth comes from the assembled `Flash Bee/Flash+Bee_.step`. The cradle allows 0.65 mm per side, combining an inferred 0.35 mm Core One+ clearance with 0.30 mm extra for the assembled case. The same opening is used on the XL. Each 1.4 mm face carries two 3.6 mm square pegs, 2 mm high. The 4.5 mm square sockets are 2.6 mm deep. The 0.45 mm per side and 0.60 mm end allowances are provisional.

[OpenSCAD source](flash-bee-twin-bolt.scad) requires BOSL2. Select `xl_preview` or `faces_preview` for an assembled view. Export `dark`, `faces`, `fit_test` or `stand` individually. To rebuild a modified XL model, export `xl_body` and `xl_bolts` in their common coordinates and load them together as parts of one object. Assign the body to Tool 1 and the bolts to Tool 2.

Run `uv run --python 3.13 verify.py` in this folder to check the exported solids, layer support, XL color assignments, case insertion path, USB clearance and face alignment. PrusaSlicer reported no warnings. A separate island detector flagged three low layers where the deck has a lightning cutout. Comparing the actual filled polygons on successive layers confirmed continuous support across all 372 stand layers, 17 face layers and 63 gauge layers.

The enclosure in the illustrations and viewer is adapted from “Flash Bee” by gokux on Instructables, [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/). These adapted illustrations and the viewer are shared under the same license. The display in the illustrations shows a simulated reading.
