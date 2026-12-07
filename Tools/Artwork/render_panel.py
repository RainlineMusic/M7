"""Blender 4.3, orthographic product render at 2x. Run from any directory:
blender -b --factory-startup -t 8 --python render/render_panel.py
"""
import bpy, math, os
from mathutils import Vector
from pathlib import Path
ROOT=Path(__file__).resolve().parent
TEXTURES=Path(os.getenv('R7_TEXTURES',str(ROOT/'textures')))
OUTPUT=Path(os.getenv('R7_ART_OUTPUT',str(ROOT.parent/'assets')))
OUTPUT.mkdir(parents=True,exist_ok=True)
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene=bpy.context.scene
W,H=1960,225
def xyz(x,y,z): return ((x-W/2)/100,(H/2-y)/100,z)
def material(name,col,metal=0,rough=.5,coat=0):
    m=bpy.data.materials.new(name);m.diffuse_color=(*col,1);m.use_nodes=True
    p=m.node_tree.nodes.get('Principled BSDF')
    p.inputs['Base Color'].default_value=(*col,1)
    p.inputs['Metallic'].default_value=metal;p.inputs['Roughness'].default_value=rough
    p.inputs['Coat Weight'].default_value=coat
    return m
def apply_texture(mat,id,base_dark,base_light,scale,bumpdist,bumpstrength):
    n=mat.node_tree.nodes;l=mat.node_tree.links;p=n.get('Principled BSDF')
    tex=n.new('ShaderNodeTexCoord');mapping=n.new('ShaderNodeVectorMath');mapping.operation='SCALE';mapping.inputs[3].default_value=scale;l.new(tex.outputs['Object'],mapping.inputs[0])
    def image(kind,noncolor=False):
        node=n.new('ShaderNodeTexImage');node.image=bpy.data.images.load(str(TEXTURES/f'{id}_2K-JPG_{kind}.jpg'),check_existing=True);node.extension='REPEAT'
        if noncolor:node.image.colorspace_settings.name='Non-Color'
        l.new(mapping.outputs[0],node.inputs['Vector']);return node
    color=image('Color');ramp=n.new('ShaderNodeValToRGB')
    ramp.color_ramp.elements[0].position=.02;ramp.color_ramp.elements[0].color=(*base_dark,1)
    ramp.color_ramp.elements[1].position=.7;ramp.color_ramp.elements[1].color=(*base_light,1)
    l.new(color.outputs['Color'],ramp.inputs[0]);l.new(ramp.outputs[0],p.inputs['Base Color'])
    disp=image('Displacement',True);b=n.new('ShaderNodeBump');b.inputs['Strength'].default_value=bumpstrength;b.inputs['Distance'].default_value=bumpdist;l.new(disp.outputs[0],b.inputs['Height']);l.new(b.outputs[0],p.inputs['Normal'])
    r=image('Roughness',True); rr=n.new('ShaderNodeMapRange');rr.inputs['To Min'].default_value=max(.15,p.inputs['Roughness'].default_value-.09);rr.inputs['To Max'].default_value=min(.95,p.inputs['Roughness'].default_value+.09);l.new(r.outputs[0],rr.inputs[0]);l.new(rr.outputs[0],p.inputs['Roughness'])
    return mat
panel=apply_texture(material('Black powder-coated steel',(.022,.023,.024),.25,.58,.05),'Metal027',(.0035,.0039,.0044),(.017,.0175,.018),2.6,.006,.32)
end=apply_texture(material('Rack ears — dark anodised steel',(.025,.025,.026),.4,.54),'Metal027',(.004,.0041,.0044),(.012,.012,.013),2.4,.003,.16)
lid=material('Satin steel cover',(.20,.205,.21),.68,.45)
surround=apply_texture(material('Dark studio enclosure backing',(.018,.017,.016),.24,.64),'Metal027',(.003,.0028,.0025),(.011,.010,.0095),1.3,.003,.13)
black=material('Edge and hardware shadow',(.007,.0075,.008),.12,.53)
case=apply_texture(material('Upper case graphite',(.062,.063,.064),.62,.49),'Metal027',(.015,.016,.018),(.046,.048,.05),2.0,.003,.20)
silver=apply_texture(material('Satin aluminium silver',(.72,.73,.73),.71,.38,.12),'Metal009',(.53,.54,.55),(.74,.75,.75),2.4,.0015,.12)
silverSide=apply_texture(material('Machined aluminium edge',(.61,.62,.62),.82,.29),'Metal009',(.41,.43,.44),(.63,.65,.66),3.2,.002,.15)
buttons=apply_texture(material('Silver oval key cap',(.69,.70,.70),.55,.40,.07),'Metal009',(.54,.55,.56),(.72,.73,.74),3.0,.001,.10)
screen=material('Smoked red-black optical filter',(.0025,.0017,.0018),.03,.27,.15)
trim=material('Black optical bezel',(.002,.0023,.0027),.09,.44)
ledOff=material('LED recessed ruby lens',(.16,.004,.006),.1,.23,.2)
# Apply only material changes; geometry, camera and lighting stay identical.
import sys
sys.path.insert(0,str(ROOT))
from theme_materials import apply_theme
if os.getenv('R7_THEME')=='light':
    for mat in (panel,end,case,lid):
        p=mat.node_tree.nodes.get('Principled BSDF')
        for sock in ('Base Color','Metallic','Roughness'):
            for link in list(p.inputs[sock].links):mat.node_tree.links.remove(link)
        p.inputs['Base Color'].default_value=(.68,.67,.63,1)
        p.inputs['Metallic'].default_value=.12
        p.inputs['Roughness'].default_value=.53
    for mat in (silver,silverSide,buttons):
        p=mat.node_tree.nodes.get('Principled BSDF')
        for link in list(p.inputs['Base Color'].links):mat.node_tree.links.remove(link)
        p.inputs['Base Color'].default_value=(.12,.125,.13,1)
else:
    apply_theme(panel,end,case,lid)
def finish(o,mat,bev=0,segments=4,smooth=True):
    o.data.materials.append(mat)
    if bev:
        mod=o.modifiers.new('Precision edge radius','BEVEL');mod.width=bev;mod.segments=segments
    if smooth:
        for p in o.data.polygons:p.use_smooth=True
        n=o.modifiers.new('Weighted face normals','WEIGHTED_NORMAL');n.keep_sharp=True;n.weight=80
    return o
def box(name,x,y,w,h,z0,z1,mat,bev=.015):
    bpy.ops.mesh.primitive_cube_add(size=1,location=xyz(x,y,(z0+z1)/2));o=bpy.context.object;o.name=name;o.dimensions=(w/100,h/100,z1-z0);bpy.ops.object.transform_apply(location=False,rotation=False,scale=True);return finish(o,mat,bev)
def ellipse(name,x,y,w,h,z0,z1,mat,bev=.01):
    bpy.ops.mesh.primitive_cylinder_add(vertices=128,radius=1,depth=z1-z0,location=xyz(x,y,(z0+z1)/2));o=bpy.context.object;o.name=name;o.scale=(w/200,h/200,1);bpy.ops.object.transform_apply(location=False,rotation=False,scale=True);return finish(o,mat,bev,5)
def round_rect(name,x,y,w,h,r,z0,z1,mat):
    vs=[];n=12
    for cx,cy,a in [(w/2-r,h/2-r,0),(-w/2+r,h/2-r,90),(-w/2+r,-h/2+r,180),(w/2-r,-h/2+r,270)]:
        for j in range(n+1):
            t=math.radians(a+j*90/n);vs.append(((cx+r*math.cos(t))/100,(cy+r*math.sin(t))/100))
    nn=len(vs);verts=[(a,b,z) for z in [z0,z1] for a,b in vs];faces=[tuple(reversed(range(nn))),tuple(range(nn,nn*2))]
    for i in range(nn): j=(i+1)%nn;faces.append((i,j,j+nn,i+nn))
    mesh=bpy.data.meshes.new(name);mesh.from_pydata(verts,[],faces);mesh.update();o=bpy.data.objects.new(name,mesh);bpy.context.collection.objects.link(o);o.location=xyz(x,y,0);return finish(o,mat,0,0,False)
def cut(o,cutter):
    bpy.context.view_layer.objects.active=o
    mod=o.modifiers.new('Actual open mounting slot','BOOLEAN');mod.operation='DIFFERENCE';mod.object=cutter
    # Boolean before edge bevel
    bpy.ops.object.modifier_move_up(modifier=mod.name)
    bpy.ops.object.modifier_move_up(modifier=mod.name)
    bpy.ops.object.modifier_apply(modifier=mod.name);bpy.data.objects.remove(cutter,do_unlink=True)
# Opaque rectangular studio/rack surround, visible around the chassis and
# through the genuine open rack mounting holes. Soft physical contact shadow.
box('Full rectangular plugin backdrop',980,112.5,2400,800,-2.05,-1.54,surround,.022)
# Housing: 19-inch x 1U enclosure, slight visible lid only.
box('Chassis body',980,112.5,1760,173,-1.5,-.115,case,.025)
box('Top cover',980,27,1760,7,-1.45,-.11,lid,.018)
# Small flush fasteners in the top plate. Hardly visible at the rack angle.
for i,x in enumerate([151,510,980,1450,1809]):
    bpy.ops.mesh.primitive_cylinder_add(vertices=40,radius=.050,depth=.009,location=((x-W/2)/100,.894,-.98),rotation=(math.pi/2,0,0))
    screw=bpy.context.object;screw.name=f'Top flush screw {i+1}';finish(screw,black,.0015)

box('Shadow backing under front sections',980,112.5,1779,177,-.14,-.015,black,.015)
# Ear slots are genuine open geometry.
for x in (56,1904):
    ear=box('Left mounting ear' if x<100 else 'Right mounting ear',x,112.5,72,177,-.12,.037,end,.018)
    for yy in (48,175):
        c=round_rect('Through hole',x,yy,40,28,13.5,-.4,.4,black)
        cut(ear,c)
# Four sections with alternating real depths, as seen on the oblique M7 photograph.
# The display block stands proud; encoder is midway; input and register bank share the deepest plane.
SECTIONS=[('Input recessed',92,308,.060),('Display raised',309,933,.245),('Data encoder mid-depth',934,1283,.1525),('Register bank recessed — matches input',1284,1868,.060)]
for name,a,b,z in SECTIONS:
    box(name+' front panel', (a+b)/2,112.5,b-a-.65,176.0,-.12,z,panel,.027)
def face_at(x):
    return next((z for _,a,b,z in SECTIONS if a<=x<=b),.060)
# display window: narrow edge with chamfer, sunken red glass
dz=face_at(594)-.073
round_rect('Display recess',594,112,464,120,6,.069+dz,.084+dz,black)
glass_outer=round_rect('Optical bezel outer',594,112,460,116,5,.081+dz,.099+dz,trim)
glass=round_rect('Smoked display glass',594,112,449,106,3.5,.099+dz,.107+dz,screen)
box('Glass lower lip',594,166,443,1.2,.103+dz,.109+dz,trim,.001)
def knob(name,x,y,d,depth=.44):
    z=face_at(x)
    ellipse(name+' recessed black collar',x,y,d+9,d+9,z-.001,z+.045,black,.013)
    ellipse(name+' machined skirt',x,y,d,d,z+.029,z+depth,silverSide,.041)
    # broad face and rounded perimeter: a deeper cylindrical machined control
    ellipse(name+' satin face',x,y,d-2,d-2,z+depth-.036,z+depth+.032,silver,.028)
def button(name,x,y,w=50,h=30):
    z=face_at(x)
    ellipse(name+' socket',x,y,w+4,h+4,z-.001,z+.027,black,.012)
    ellipse(name+' machined sidewall',x,y,w,h,z+.022,z+.103,silverSide,.017)
    ellipse(name+' gently curved metal key cap',x,y,w-.6,h-.6,z+.077,z+.158,buttons,.035)
knob('Input',219,112,83,.46)
knob('Data encoder',1023,111,113,.55)
knob('Power selector',1760,75,54,.34)
button('Previous',867,82,50,31);button('Next',867,145,50,31)
for x, lab in [(1149,['Prog','System','Edit']),(1215,['Reg','Store','Enter'])]:
    for y,name in zip([58,109,160],lab):button(name,x,y,51,30)
for x,n in zip([1344,1429,1514,1599],range(1,5)):button(f'Favorite {n}',x,64,51,30)
knob('Wet mix',1674,144.5,54,.34)
# Camera at 5 degrees above the face; no perspective distortion.
cam=bpy.data.cameras.new('Orthographic front camera');cam.type='ORTHO';cam.ortho_scale=W/100
o=bpy.data.objects.new('Orthographic front camera',cam);bpy.context.collection.objects.link(o)
o.location=(0,4.3,32);o.rotation_euler=(-math.atan2(4.3,32),0,0);scene.camera=o
def light(name,loc,energy,color,width,height):
    data=bpy.data.lights.new(name,'AREA');data.energy=energy;data.color=color;data.shape='RECTANGLE';data.size=width;data.size_y=height
    o=bpy.data.objects.new(name,data);bpy.context.collection.objects.link(o);o.location=loc;o.rotation_euler=(-o.location+Vector((0,0,.1))).to_track_quat('-Z','Y').to_euler()
light('Large warm studio softbox',(-7.5,7,9),2150,(1,.94,.87),8.5,3.8)
light('Cool fill card',(8,1,9),480,(.89,.95,1),10,6)
light('Long edge highlight',(0,6,2.4),760,(1,.98,.94),19,1.6)
light('Lower silver fill',(-2,-6,7),180,(.92,.95,1),12,3)
world=bpy.data.worlds.new('Studio ambient');scene.world=world;world.use_nodes=True
world.node_tree.nodes['Background'].inputs[0].default_value=(.38,.40,.43,1);world.node_tree.nodes['Background'].inputs[1].default_value=.23
scene.render.engine='CYCLES';scene.cycles.samples=int(os.getenv('SAMPLES','160'));scene.cycles.use_denoising=os.getenv('R7_DENOISE','0')=='1'
scene.render.resolution_x=W*3;scene.render.resolution_y=H*3;scene.render.resolution_percentage=int(os.getenv('RENDER_PERCENT','100'))
scene.render.image_settings.file_format='PNG';scene.render.image_settings.color_mode='RGBA';scene.render.film_transparent=False
scene.view_settings.view_transform='AgX';scene.view_settings.look='AgX - Base Contrast';scene.view_settings.exposure=.1
theme=os.getenv('R7_THEME','classic')
scene.render.filepath=str(OUTPUT/('hardware.png' if theme=='classic' else 'hardware_'+theme+'.png'))
if os.getenv('SAVE_SCENE','0')=='1':
    bpy.context.preferences.filepaths.save_version=0
    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=str(OUTPUT/('r7_faceplate_'+theme+'.blend')))
    bpy.ops.file.make_paths_relative();bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=str(OUTPUT/('r7_faceplate_'+theme+'.blend')))
if os.getenv('R7_SCENE_ONLY','0')!='1':
    bpy.ops.render.render(write_still=True)
