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
The two illustrated themes use transparent pigment masks from
`Tools/Artwork/theme-art/`; the masks are projected onto the housing material,
not placed over the rendered interface. The silver controls and optical glass
retain their original materials. `make_theme_art.py` recreates the masks using
Pillow and Noto CJK / DejaVu Sans. The supplied masks do not require these
fonts at render time.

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
