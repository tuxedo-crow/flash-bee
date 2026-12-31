# Twin Bolt

A desk stand for the **original soldered Flash Bee** in gokux’s yellow case. Two lightning bolts keep the Bee from tipping forward. Tapered bolsters behind the bolts catch the sides of the case above and below its narrow waist. The case still rests on its lower sloping edges with the screen tilted back 22°. The bottom switch and right USB port stay accessible. The deeper 30 mm solderless case needs a different cradle.

**Already have the original stand?** [Print just the bolster pair](exports/flash-bee-twin-bolt_bolsters.core1.stl). For a new stand, the bolsters print as part of the base in every version, including the plain one-color stand.

| Prusa XL · yellow bolts throughout | Single extruder · yellow faces with a dark rim |
| --- | --- |
| ![The Bee between two yellow lightning bolts](views/xl.jpg) | ![The same stand with dark edges around the yellow faces](views/faces.jpg) |
| [Open the XL project](exports/flash-bee-twin-bolt-xl.3mf) · one print | [Dark stand](exports/flash-bee-twin-bolt_dark.core1.stl) + [yellow pair](exports/flash-bee-twin-bolt_faces.core1.stl) · two prints |
| 4 h 14 min · 72.26 g | 2 h 34 min · 46.80 g |

[Rotate the stand offline](views/rotate.html) to compare versions. Select **Retrofit** and **Separate bolsters** to see the side pieces, or **Add-on faces** and **Separate faces** to see the sockets. Download the HTML file and open it locally if your repository viewer shows the source.

## Add bolsters to an existing stand

Print the [two bolsters](exports/flash-bee-twin-bolt_bolsters.core1.stl) at 100%, flat sides down and raised pads up. The pair uses about 5 g of PETG. Teal highlights the new parts in these views. Any single color will work.

| Slide in from the sides, viewed from behind | Check the fit from the front |
| --- | --- |
| ![The two teal bolsters slide in with their raised pads facing inward](views/bolsters.jpg) | ![The installed bolsters flank the case behind the yellow bolts](views/bolsters-installed.jpg) |

1. Remove the Bee. Stand each bolster on its wide end with the raised pad toward the middle. The long straight edge follows the back of the lightning bolt.
2. Slide each piece inward along the deck until the pad rests against the outer face of the sloped seat. Hold both in place or tape them temporarily. Lower the Bee between the flared tips and check that it seats and lifts out freely. The USB plug should clear the right tip.
3. Remove the Bee again. If the fit is good, use small dots of PETG-compatible adhesive on the pad and the edge that meets the bolt. Keep glue off the case contact surfaces. Hold the pieces flush and let the adhesive cure before docking the Bee.

## Check the fit first

Before a full print, try the [small gauge](exports/flash-bee-twin-bolt_fit_test.core1.stl) at 100% on the same printer. The original stand has been tried with the Bee. The new side fit has been checked in CAD and still needs a physical test.

1. Set the gauge on the desk with the short stops toward you. Hold the Bee upright, screen toward you and back against the rear stops. Keep holding it throughout the test.
2. Lower the Bee gently between the tall side tabs. Both sloped edges should seat together, the front should clear the two short stops, and the switch should move freely over the opening. Stop if it binds.

| Opening toward you | Both lower edges seated |
| --- | --- |
| ![The two tall outside tabs check the case width](views/gauge-empty.jpg) | ![The lower sides of the case between the tabs with the switch clear](views/gauge-seated.jpg) |

The gauge checks the 52.4 mm side opening at the lower wide section, the 22 mm front-to-back gap and the sloped seats. It omits the full-height tips, tilt, cable guide and faceplate sockets.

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
| Bolster pair for an existing stand | [13 min 42 s · 5.00 g · Tool 1](exports/flash-bee-twin-bolt_bolsters.xl.bgcode) | [12 min 33 s · 4.84 g](exports/flash-bee-twin-bolt_bolsters.core1.bgcode) |
| Fit gauge | [9 min 52 s · 1.22 g · Tool 1](exports/flash-bee-twin-bolt_fit_test.xl.bgcode) | [9 min 16 s · 1.14 g](exports/flash-bee-twin-bolt_fit_test.core1.bgcode) |
| Complete two-color stand | [4 h 14 min 1 s · 72.26 g](exports/flash-bee-twin-bolt-xl.bgcode) | — |
| Dark stand with sockets | — | [2 h 24 min 43 s · 44.16 g](exports/flash-bee-twin-bolt_dark.core1.bgcode) |
| Yellow faces, pair | — | [8 min 48 s · 2.64 g](exports/flash-bee-twin-bolt_faces.core1.bgcode) |
| Optional [plain stand without sockets](exports/flash-bee-twin-bolt_stand.core1.stl) | — | [2 h 22 min 49 s · 43.96 g](exports/flash-bee-twin-bolt_stand.core1.bgcode) |

PrusaSlicer 2.9.8 estimates exclude the gauge and retrofit pair from stand totals. The XL job uses 51.29 g dark and 20.97 g yellow. Its total includes 26.71 g for the wipe tower across 329 tool changes.

- **XL** uses `My XL` HF0.4, `0.20mm STRUCTURAL @XLIS 0.4` and `Overture PETG 240C`. Build volume is 360 × 360 × 360 mm.
- **Core One+** uses HF0.4, `0.20mm STRUCTURAL @COREONE 0.4` and `Elegoo Rapid PETG @COREONE HF0.4`. Build volume is 250 × 220 × 270 mm.
- **Stand dimensions** are 110.5 × 93.6 × 74.4 mm including the bolt tips. The deck occupies 79.2 × 93.6 mm. The bolster pair prints in 137.2 × 32.5 × 4.6 mm, the faces in 82.2 × 71.0 × 3.4 mm and the gauge in 55.1 × 24.7 × 17 mm.

## Geometry and verification

The assembled `Flash Bee/Flash+Bee_.step` measures 51.477 mm across the wide sections and 20.694 mm deep. Both printers use the same cradle. The 52.4 mm opening gives about 0.46 mm per side on the model and flares to 55.6 mm at the tips. The design uses a rounded 51.5 mm width plus an inferred 0.35 mm Core One+ clearance and 0.10 mm extra per side. That side clearance is provisional. The 22 mm front-to-back opening retains the original 0.65 mm allowance per side.

Each 1.4 mm face carries two 3.6 mm square pegs, 2 mm high. The 4.5 mm square sockets are 2.6 mm deep. The 0.45 mm per side and 0.60 mm end allowances are provisional.

[OpenSCAD source](flash-bee-twin-bolt.scad) requires BOSL2. Select `xl_preview` or `faces_preview` for an assembled view. Export `bolsters`, `dark`, `faces`, `fit_test` or `stand` individually. To rebuild a modified XL model, export `xl_body` and `xl_bolts` in their common coordinates and load them together as parts of one object. Assign the body to Tool 1 and the bolts to Tool 2.

Run `uv run --python 3.13 verify.py` here to check exported solids, layer support, XL colors, insertion, side restraint, USB clearance and face alignment. In the CAD check, a 2° sideways roll about the midpoint between the test patches brings opposite sides of the case into contact with the bolsters. Print tolerances and flex can change the actual play.

PrusaSlicer reported no warnings. A separate OpenSCAD check flagged three low layers at the lightning cutout. Comparing the filled polygons on successive layers confirmed continuous support across all 372 stand layers, 23 bolster layers, 17 face layers and 85 gauge layers.

The enclosure in the illustrations and viewer is adapted from “Flash Bee” by gokux on Instructables, [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/). These adapted illustrations and the viewer are shared under the same license. The display in the illustrations shows a simulated reading.
