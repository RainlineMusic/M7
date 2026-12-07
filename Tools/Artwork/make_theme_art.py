"""Generate hand-placed paint layers for the R7 Blender materials.

These are transparent pigment maps, not photographs of a device. All geometry,
lighting, marks and controls come from render_panel.py. Seeded for repeatability.
Requires Pillow and the fonts specified below.
"""
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import math, random
from pathlib import Path
OUT=Path(__file__).resolve().parent/'theme-art'; OUT.mkdir(exist_ok=True)
S=3; W,H=1960*S,225*S
random.seed(317)
def xy(p): return tuple(int(v*S) for v in p)
def stroke(d,pts,fill,width): d.line([xy(p) for p in pts], fill=fill, width=int(width*S), joint='curve')
def ellipse(d,box,fill,outline=None,width=1): d.ellipse(xy(box),fill=fill,outline=outline,width=int(width*S))
def poly(d,pts,fill): d.polygon([xy(p) for p in pts],fill=fill)
def text(d,pos,t,size,fill,font,stroke_width=0,stroke_fill=None):
 f=ImageFont.truetype(font,size*S);d.text(xy(pos),t,font=f,fill=fill,stroke_width=stroke_width*S,stroke_fill=stroke_fill)
serif='/usr/share/fonts/opentype/noto/NotoSerifCJK-Bold.ttc'
sans='/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
# Street paint: irregular overlapping bubble forms with selected hand-drawn tags.
im=Image.new('RGBA',(W,H));d=ImageDraw.Draw(im)
colors=[(48,143,173,220),(153,80,130,220),(186,57,79,210),(195,162,63,205),(212,213,200,215)]
for cx,cy,s,col in [(330,186,65,colors[0]),(520,190,67,colors[4]),(705,191,70,colors[2]),(128,49,42,colors[2]),(1780,173,63,colors[1]),(1830,67,42,colors[0]),(1450,189,49,colors[0])]:
 for i in range(-2,3):
  x=cx+i*s*.39; y=cy+random.uniform(-12,10); rad=s*random.uniform(.32,.54)
  ellipse(d,(x-rad,y-rad*.75,x+rad,y+rad*.75),(8,9,10,215))
  ellipse(d,(x-rad+4,y-rad*.75+4,x+rad-4,y+rad*.75-4),col)
  stroke(d,[(x-rad*.45,y-rad*.33),(x-rad*.24,y-rad*.53),(x+rad*.05,y-rad*.48)],(241,235,213,125),2)
for i in range(10):
 x=random.choice([random.uniform(95,300),random.uniform(915,1010),random.uniform(1280,1850)]); y=random.choice([35,185]); color=random.choice(colors)
 pts=[(x+random.uniform(-24,24)+j*13,y+random.uniform(-20,20)) for j in range(4)]
 stroke(d,pts,color,random.choice([3,5,7]));
 if i%2==0: stroke(d,[(x,y),(x+random.uniform(-3,3),y+random.uniform(15,35))],color,2)
# Big, imperfect outlined painted lettering, broken up by overlapping tags.
for x,y,word,size,col in [(335,153,'ECHO',45,colors[0]),(580,157,'R7',42,colors[4]),(1300,153,'ASTR',38,colors[4]),(1690,154,'FLOW',34,colors[1])]:
 text(d,(x,y),word,size,col,sans,stroke_width=3,stroke_fill=(11,12,13,220))
 stroke(d,[(x+4,y+size+4),(x+size*.7,y+size+1),(x+size*1.4,y+size+7)],(235,219,206,130),2)
for x,y in [(100,26),(260,40),(726,190),(910,35),(1360,30),(1490,190),(1765,190)]:
 for i in range(3):
  length=random.randrange(8,25);col=random.choice(colors)
  stroke(d,[(x+i*6,y),(x+i*6+random.uniform(-1,1),y+length)],col,random.choice([1,2]))
# Tag calligraphy is constructed from uneven, intersecting strokes.
for cx,cy in [(275,60),(865,184),(1305,55),(1670,54)]:
 for k in range(4):
  x=cx+k*9; stroke(d,[(x,cy+18),(x+random.uniform(0,7),cy-7),(x+random.uniform(9,15),cy+12)],(229,224,205,225),2.6)
 stroke(d,[(cx-4,cy+9),(cx+43,cy-3)],(235,229,212,210),2)
# Aerated pigment, concentrated around painted regions.
for _ in range(11500):
 x=random.randrange(W);y=random.randrange(H); a=im.getpixel((x,y))[3]
 if a and random.random()<.30:
  rr=random.choice((1,1,2,3));d.ellipse((x-rr,y-rr,x+rr,y+rr),fill=(random.randrange(150,241),random.randrange(135,218),random.randrange(120,205),random.randrange(25,110)))
# Keep manufacturer markings legible and avoid painting over the R7 mark.
d.rectangle(xy((1290,146,1575,225)),fill=(0,0,0,0))
d.rectangle(xy((120,16,179,62)),fill=(0,0,0,0))
im.save(OUT/'street_art.png',optimize=True)
# Japanese paint: sun / mountain, wave crests, sakura, torii and koi.
im=Image.new('RGBA',(W,H));d=ImageDraw.Draw(im)
cream=(214,196,157,225); navy=(29,77,99,235); red=(164,48,42,230); gold=(180,143,74,225);pink=(193,127,137,225)
ellipse(d,(934,20,1047,133),red)
poly(d,[(966,118),(1050,43),(1136,119)],navy);poly(d,[(1018,72),(1050,43),(1081,71),(1066,66),(1053,71),(1040,65)],cream)
# Waves follow the lower perimeter, leaving controls and label overlays intact.
for x in range(330,1810,78):
 y=198+random.uniform(-7,6)
 stroke(d,[(x-24,y+17),(x-8,y+7),(x+10,y-3),(x+27,y-5),(x+36,y+3),(x+29,y+11),(x+16,y+11)],navy,14)
 stroke(d,[(x-24,y+14),(x-8,y+4),(x+10,y-7),(x+26,y-8),(x+35,y),(x+26,y+7)],cream,4)
# Five-petal blossoms on asymmetrical branches.
for x0,y0,x1,y1 in [(145,18,380,150),(1285,190,1490,24),(1580,26,1695,102)]:
 stroke(d,[(x0,y0),((x0+x1)/2,(y0+y1)/2+12),(x1,y1)],(111,68,58,210),3)
 for i in range(8):
  t=random.random();x=x0+(x1-x0)*t+random.uniform(-12,12);y=y0+(y1-y0)*t+random.uniform(-14,14)
  for k in range(5):
   a=k*math.tau/5; dx=math.cos(a)*5;dy=math.sin(a)*5;ellipse(d,(x+dx-4,y+dy-4,x+dx+4,y+dy+4),pink)
  ellipse(d,(x-2,y-2,x+2,y+2),gold)
# Torii gates, deliberately kept below the favourite controls.
poly(d,[(1520,148),(1620,148),(1614,155),(1526,155)],red)
for x in [1535,1603]: poly(d,[(x,154),(x+7,154),(x+5,200),(x-2,200)],red)
poly(d,[(1530,165),(1611,165),(1611,170),(1530,170)],red)
# Stylised koi near right rack edge.
ellipse(d,(1725,146,1815,190),cream);poly(d,[(1805,165),(1840,146),(1832,169),(1840,191),(1804,178)],cream)
for x,y in [(1750,150),(1775,166),(1790,150)]: ellipse(d,(x,y,x+18,y+13),red)
ellipse(d,(1732,159,1738,165),(21,30,31,255))
for x in range(1750,1802,8):
 for y in range(156,182,7):
  if ((x-1770)/43)**2+((y-168)/20)**2<1:
   stroke(d,[(x-3,y-2),(x,y),(x+3,y-2)],(105,85,66,130),1)
stroke(d,[(1737,174),(1747,179),(1755,179)],(73,64,55,180),1)
for x,y in [(712,38),(1200,36),(1255,42),(1600,200)]:
 for k in range(3):
  ellipse(d,(x+k*12,y-k*2,x+24+k*12,y+11-k*2),gold)
  stroke(d,[(x+3+k*12,y+5-k*2),(x+14+k*12,y+3-k*2)],(45,58,57,160),1)
text(d,(285,78),'東京',39,cream,serif);text(d,(1640,34),'響',42,cream,serif)
d.rectangle(xy((1290,151,1540,225)),fill=(0,0,0,0))
d.rectangle(xy((120,16,179,62)),fill=(0,0,0,0))
im.save(OUT/'j_art.png',optimize=True)
