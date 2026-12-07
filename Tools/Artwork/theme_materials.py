"""Coatings only. Shared model-space planar UVs and independent PBR maps."""
import bpy, os
from pathlib import Path
def apply_theme(panel,end,case,lid):
    theme=os.getenv('R7_THEME','classic')
    if theme=='classic': return
    folder=Path(__file__).parent/'theme-art'/theme
    for mat in (panel,end,case,lid):
        n=mat.node_tree.nodes;l=mat.node_tree.links;bs=n.get('Principled BSDF')
        # Matte pigment suppresses the neutral specular veil of the powdercoat.
        bs.inputs['Specular IOR Level'].default_value=.16
        bs.inputs['Coat Weight'].default_value=0
        old=next((x.from_socket for x in bs.inputs['Base Color'].links),None)
        geom=n.new('ShaderNodeNewGeometry')
        sep=n.new('ShaderNodeSeparateXYZ');l.new(geom.outputs['Position'],sep.inputs[0])
        vec=n.new('ShaderNodeCombineXYZ')
        for axis,offset,span in [('X',9.8,19.6),('Y',1.125,2.25)]:
            add=n.new('ShaderNodeMath');add.operation='ADD';add.inputs[1].default_value=offset
            source=sep.outputs[axis]
            if axis=='Y' and mat in (case,lid):
                # Unfold the visible top surface along depth instead of stretching
                # a single row of the frontal texture along the Z axis.
                depth=n.new('ShaderNodeMath');depth.operation='MULTIPLY_ADD';depth.inputs[1].default_value=.55;depth.inputs[2].default_value=.90
                l.new(sep.outputs['Z'],depth.inputs[0]);source=depth.outputs[0]
            l.new(source,add.inputs[0])
            div=n.new('ShaderNodeMath');div.operation='DIVIDE';div.inputs[1].default_value=span;l.new(add.outputs[0],div.inputs[0]);l.new(div.outputs[0],vec.inputs[axis])
        def tex(name):
            t=n.new('ShaderNodeTexImage');t.label=name;t.image=bpy.data.images.load(str(folder/(name+'.png')),check_existing=True)
            if name!='base_color':t.image.colorspace_settings.name='Non-Color'
            t.extension='EXTEND';l.new(vec.outputs[0],t.inputs['Vector']);return t.outputs['Color']
        mix=n.new('ShaderNodeMixRGB');mix.label='Old black finish / spray pigment'
        if old:l.new(old,mix.inputs[1])
        else:mix.inputs[1].default_value=(.009,.009,.009,1)
        l.new(tex('coverage'),mix.inputs[0]);l.new(tex('base_color'),mix.inputs[2])
        wear=n.new('ShaderNodeMixRGB');wear.label='Local exposed metal';l.new(tex('edge_wear'),wear.inputs[0]);l.new(mix.outputs[0],wear.inputs[1]);wear.inputs[2].default_value=(.26,.25,.23,1)
        l.new(wear.outputs[0],bs.inputs['Base Color']);l.new(tex('roughness'),bs.inputs['Roughness']);l.new(tex('metallic'),bs.inputs['Metallic'])
        bump=n.new('ShaderNodeBump');bump.inputs['Strength'].default_value=.25;bump.inputs['Distance'].default_value=.002
        previous=next((x.from_socket for x in bs.inputs['Normal'].links),None)
        if previous:l.new(previous,bump.inputs['Normal'])
        l.new(tex('bump'),bump.inputs['Height']);l.new(bump.outputs[0],bs.inputs['Normal'])
