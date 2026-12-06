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
