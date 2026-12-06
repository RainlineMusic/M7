"""Convert the silkscreen typography into platform-independent SVG paths.
The reference lettering is approximated with Liberation Sans (Arial-compatible).
Run with fonttools installed; the demo can use the generated file independently.
"""
from pathlib import Path
import math, re, xml.etree.ElementTree as ET
from copy import deepcopy
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
ROOT=Path(__file__).resolve().parent
import os
font_dir=Path(os.getenv('R7_FONT_DIR','/usr/share/fonts/truetype/liberation'))
regular=TTFont(font_dir/'LiberationSans-Regular.ttf')
italic=TTFont(font_dir/'LiberationSans-Italic.ttf')
html=(ROOT/'label-source.html').read_text()
svgraw=re.search(r'<svg class="silkscreen".*?</svg>',html,re.S).group()
svg=ET.fromstring(svgraw)
def get_path(el,attrs):
    font=italic if attrs.get('font-style')=='italic' else regular
    glyphs=font.getGlyphSet()
    cmap=font.getBestCmap()
    units=font['head'].unitsPerEm
    fs=float(attrs.get('font-size','16'))
    spacing=float(attrs.get('letter-spacing','0'))
    y=float(attrs['y']);x=float(attrs['x'])
    names=[cmap.get(ord(c),'space') for c in el.text or '']
    widths=[font['hmtx'][n][0]*fs/units for n in names]
    width=sum(widths)+spacing*max(0,len(names)-1)
    if attrs.get('textLength'):
        display_width=float(attrs['textLength']);scalex=display_width/width
    else:display_width=width;scalex=1
    if attrs.get('text-anchor')=='middle':x-=display_width/2
    elif attrs.get('text-anchor')=='end':x-=display_width
    d=[];advance=0
    for n,w in zip(names,widths):
        p=SVGPathPen(glyphs);tp=TransformPen(p,(fs/units*scalex,0,0,-fs/units,x+advance*scalex,y))
        glyphs[n].draw(tp)
        d.append(p.getCommands());advance+=w+spacing
    path=ET.Element('path',{k:v for k,v in el.attrib.items() if k not in ('x','y','font-size','font-style','font-weight','textLength','lengthAdjust','text-anchor','letter-spacing')})
    path.set('d',' '.join(d));return path
def walk(node,attrs):
    attrs={**attrs,**node.attrib}
    for i,child in enumerate(list(node)):
        if child.tag=='text':node[i]=get_path(child,{**attrs,**child.attrib})
        else:walk(child,attrs)
walk(svg,{})
# Static label artwork includes all printed markings; omit moving markers and indicator.
static=ET.Element('svg',{'xmlns':'http://www.w3.org/2000/svg','viewBox':'0 0 1960 225','width':'1960','height':'225'})
static.append(deepcopy(svg[0]))
for el in static.iter():
    if el.attrib.get('id')=='gain-scale':
        for i in range(11):
            a=math.radians(-135+i*27);r=54.2
            ET.SubElement(el,'circle',{'cx':f'{219+r*math.sin(a):.3f}','cy':f'{112.3-r*math.cos(a):.3f}','r':'2.65' if i==5 else '1.8'})
(ROOT.parent.parent/'Assets'/'silkscreen.svg').write_text(ET.tostring(static,encoding='unicode'))
# Also provide a fully path-converted version of the interactive overlay for integration.
# Keep the readable source index.html unchanged.
svg.set('xmlns','http://www.w3.org/2000/svg');svg.set('width','1960');svg.set('height','225')
# interactive source is retained in label-source.html
