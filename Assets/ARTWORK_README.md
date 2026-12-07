# R7 Verb artwork

Original independent Rainline hardware-style interface, revised v0.3.1.
Logical canvas 1960 × 225. The full panel is a 5880 × 675 Blender Cycles
render. Mix is actual collar, aluminum skirt, and satin-face mesh geometry
at the former Tap position. The separate preset browser has its own
machined frame and recessed smoked glass rendered in Blender.

* `hardware.jpg`, `browser.jpg`: high-quality JPEG exports from the Cycles
  renders (quality 96, 4:4:4); no text is baked in.
* `silkscreen.svg`: outlined Liberation Sans lettering drawn directly at the
  display scale. Dynamic front display and preset rows use the original
  Rainline 5×7 glyphs; the browser headings use the bundled OFL font.
* `panel-layout.json`: logical control positions.
* `../Tools/Artwork`: reproducible Blender source and vector label exporter.

Run with Blender 4.3+ and the six original ambientCG CC0 Metal009 and Metal027
2K texture maps from the original Rainline panel source archive, placed in
a texture directory. No external assets are loaded by the plug-in.

```sh
R7_TEXTURES=/path/to/textures R7_ART_OUTPUT=/path/to/output SAMPLES=64 SAVE_SCENE=1 blender -b --factory-startup -t 8 --python Tools/Artwork/render_panel.py
R7_ART_OUTPUT=/path/to/output SAVE_SCENE=1 blender -b --factory-startup -t 4 --python Tools/Artwork/render_browser.py
python Tools/Artwork/export_labels.py
```

Convert the two resulting PNGs to RGB JPEG quality 96, subsampling 0, and put
them in Assets. Render scripts save the editable Blender files when
SAVE_SCENE=1. Font copyright and SIL OFL text accompany the embedded font.

## Theme coatings

The render source uses `R7_THEME=classic`, `street_art`, `j_art`,
`freak_orange` or `cold_mint`. Theme materials are applied to the four
original housing materials only, before any geometry is built. All scenes
retain the same objects, camera, lights, output size and 3D control meshes.
The two illustrated themes use a continuous raster pigment atlas.
Generate the material maps first as described below. The silver controls
and optical glass retain their original materials.

```sh
R7_THEME=cold_mint R7_TEXTURES=/path/to/textures R7_ART_OUTPUT=/path/to/output SAMPLES=128 SAVE_SCENE=1 blender -b --factory-startup -t 8 --python Tools/Artwork/render_panel.py
```

The `SAVE_SCENE=1` `.blend` includes packed image dependencies. Use
`R7_SCENE_ONLY=1` together with it to save a scene without rendering. The
optional `R7_DENOISE=1` requires a Blender build with OpenImageDenoise.
Convert output images to RGB JPEG at quality 96, 4:4:4. `hardware.jpg` remains
the unchanged Classic resource. The other resources are embedded into the
plugin; a single cached image is displayed by all editor instances. The theme
selection is stored in the user's application settings, independent of sound
parameters and presets.

### Revised reference-based coatings

The original simple pigment illustrations are superseded by the continuous
raster atlas `Tools/Artwork/theme-art/reference_atlas.png`, reconstructed
from the two approved reference photographs after an initial direct extraction
and masked interpolation pass. The atlas contains only pigment artwork, no
hardware. It is fitted to the housing footprint; separate depth projection
prevents striping on the top cover. Label regions are softly darkened in the
pigment map without changing the silkscreen.

Run `python Tools/Artwork/make_theme_maps.py` (Pillow, NumPy, SciPy) to
reproduce the final six maps per theme. The generated per-theme folders contain
base color, roughness, bump, metallic, paint coverage, and edge wear PNGs.
The coating mixes each pigment with the original black finish using coverage,
and introduces exposed metal only through the edge wear mask. The original
geometry and controls are untouched. Classic bypasses all theme material changes.

For a direct extraction experiment only, pass the four original reference
paths followed by iteration number 1. Iteration 2 uses the reconstructed atlas;
iteration 3 fits the artwork and adjusts surface contrast for the final render.

### Reference registration (v3)

The final themes use the four registered `*_reference_pigment.png` maps
in theme-art, extracted from the approved photos. Control positions guide
piecewise horizontal alignment so original motifs retain their proportions
and placement. Only occluded features and printed lettering are inpainted.
The source extraction script accepts the four references in the order
Street Art, J-Art, Freak Orange and Cold Mint. Run make_theme_maps.py
without arguments to regenerate the final material maps from the registered
pigment images. This also derives the orange and mint paint coverage from
the measured dark patches in their reference images; the color maps
represent saturated pigments, and the separate coverage map exposes
the old dark coating where appropriate. The original reconstruction atlas
is retained for the earlier iteration only.
