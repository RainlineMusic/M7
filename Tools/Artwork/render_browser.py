"""Render the R7 preset browser's own machined enclosure using Blender."""
import bpy, os, math
from pathlib import Path
from mathutils import Vector
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
s=bpy.context.scene
def mat(name,col,rough,metal):
 m=bpy.data.materials.new(name);m.use_nodes=True;p=m.node_tree.nodes.get('Principled BSDF');p.inputs['Base Color'].default_value=(*col,1);p.inputs['Roughness'].default_value=rough;p.inputs['Metallic'].default_value=metal
 return m
metal=mat('Graphite powder coat',(.019,.0195,.020),.57,.35);glass=mat('Smoked display glass',(.003,.0017,.0018),.4,.04);edge=mat('Dark bevel',(.008,.008,.009),.4,.5);silver=mat('Satin aluminum',(.25,.26,.27),.4,.65)
n=metal.node_tree.nodes;l=metal.node_tree.links;t=n.new('ShaderNodeTexNoise');t.inputs['Scale'].default_value=160;t.inputs['Detail'].default_value=2;b=n.new('ShaderNodeBump');b.inputs['Strength'].default_value=.18;b.inputs['Distance'].default_value=.008;l.new(t.outputs['Fac'],b.inputs['Height']);l.new(b.outputs['Normal'],n.get('Principled BSDF').inputs['Normal'])
def box(name,x,y,w,h,z,depth,material,r):
 bpy.ops.mesh.primitive_cube_add(size=1,location=((x-275)/100,(195-y)/100,z));o=bpy.context.object;o.name=name;o.dimensions=(w/100,h/100,depth);bpy.ops.object.transform_apply(location=False,rotation=False,scale=True);o.data.materials.append(material)
 v=o.modifiers.new('Machined radius','BEVEL');v.width=r;v.segments=5
 o.modifiers.new('Normals','WEIGHTED_NORMAL')
box('Frame',275,195,550,390,0,.12,metal,.055)
# Layout-independent glass field; dynamic list widgets sit inside it.
box('Recessed bezel',275,224,528,308,.072,.028,edge,.065)
box('Optical window',275,224,516,296,.095,.025,glass,.04)
for x in (10,540):
 for y in (10,380):
  bpy.ops.mesh.primitive_cylinder_add(vertices=32,radius=.023,depth=.012,location=((x-275)/100,(195-y)/100,.071));bpy.context.object.data.materials.append(silver)
cam=bpy.data.cameras.new('Front');cam.type='ORTHO';cam.ortho_scale=5.5;o=bpy.data.objects.new('Front',cam);s.collection.objects.link(o);o.location=(0,0,12);s.camera=o
def light(name,pos,power,size):
 d=bpy.data.lights.new(name,'AREA');d.energy=power;d.shape='DISK';d.size=size;o=bpy.data.objects.new(name,d);s.collection.objects.link(o);o.location=pos;o.rotation_euler=(-o.location).to_track_quat('-Z','Y').to_euler()
light('Key',(-3,4,6),200,5);light('Fill',(3,-2,7),90,5)
s.world.use_nodes=True;s.world.node_tree.nodes['Background'].inputs[1].default_value=.25
s.render.engine='CYCLES';s.cycles.samples=32;s.cycles.use_denoising=False;s.render.resolution_x=1100;s.render.resolution_y=780;s.render.resolution_percentage=100
s.render.image_settings.file_format='PNG';s.render.image_settings.color_mode='RGB';s.view_settings.view_transform='AgX'
out=Path(os.getenv('R7_ART_OUTPUT',str(Path(__file__).resolve().parents[2]/'Assets')))
s.render.filepath=str(out/'browser.png')
if os.getenv('SAVE_SCENE')=='1':bpy.ops.wm.save_as_mainfile(filepath=str(out/'r7_browser.blend'))
bpy.ops.render.render(write_still=True)
