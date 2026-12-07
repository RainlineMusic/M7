"""Additional coatings applied to the existing R7 physical panel materials.

Only materials change. The original source builds every object, camera and light.
THEME: classic, street_art, j_art, freak_orange or cold_mint.
"""
import bpy, os
from pathlib import Path

def apply_theme(panel, end, case, lid):
    theme=os.getenv('R7_THEME','classic')
    if theme=='classic': return
    art=theme in ('street_art','j_art')
    if not art and theme not in ('freak_orange','cold_mint'):
        raise ValueError('Unknown R7_THEME: '+theme)
    artdir=Path(__file__).resolve().parent/'theme-art'
    for mat in (panel,end,case,lid):
        n=mat.node_tree.nodes; l=mat.node_tree.links; bs=n.get('Principled BSDF')
        old=next((x.from_socket for x in bs.inputs['Base Color'].links), None)
        coord=n.new('ShaderNodeTexCoord')
        noise=n.new('ShaderNodeTexNoise'); noise.inputs['Scale'].default_value=38.0; noise.inputs['Detail'].default_value=3.0; noise.inputs['Roughness'].default_value=.65
        l.new(coord.outputs['Object'],noise.inputs['Vector'])
        fine=n.new('ShaderNodeTexNoise'); fine.inputs['Scale'].default_value=420; fine.inputs['Detail'].default_value=2
        l.new(coord.outputs['Object'],fine.inputs['Vector'])
        if art:
            # Project a transparent pigment layer in world coordinates. Controls
            # retain their original materials, with lighting and bevels unchanged.
            geom=n.new('ShaderNodeNewGeometry'); sep=n.new('ShaderNodeSeparateXYZ');l.new(geom.outputs['Position'],sep.inputs[0])
            addx=n.new('ShaderNodeMath');addx.operation='ADD';addx.inputs[1].default_value=9.8;l.new(sep.outputs['X'],addx.inputs[0])
            divx=n.new('ShaderNodeMath');divx.operation='DIVIDE';divx.inputs[1].default_value=19.6;l.new(addx.outputs[0],divx.inputs[0])
            addy=n.new('ShaderNodeMath');addy.operation='ADD';addy.inputs[1].default_value=1.125;l.new(sep.outputs['Y'],addy.inputs[0])
            divy=n.new('ShaderNodeMath');divy.operation='DIVIDE';divy.inputs[1].default_value=2.25;l.new(addy.outputs[0],divy.inputs[0])
            vec=n.new('ShaderNodeCombineXYZ');l.new(divx.outputs[0],vec.inputs['X']);l.new(divy.outputs[0],vec.inputs['Y'])
            tex=n.new('ShaderNodeTexImage');tex.image=bpy.data.images.load(str(artdir/(theme+'.png')),check_existing=True);tex.extension='CLIP';l.new(vec.outputs[0],tex.inputs['Vector'])
            mask=n.new('ShaderNodeMath');mask.operation='MULTIPLY';l.new(tex.outputs['Alpha'],mask.inputs[0]);l.new(noise.outputs['Fac'],mask.inputs[1])
            strength=n.new('ShaderNodeMath');strength.operation='MULTIPLY_ADD';strength.inputs[1].default_value=.35;strength.inputs[2].default_value=.64;l.new(noise.outputs['Fac'],strength.inputs[0])
            l.remove(mask.inputs[1].links[0]);l.new(strength.outputs[0],mask.inputs[1])
            mix=n.new('ShaderNodeMixRGB');mix.blend_type='MIX';l.new(mask.outputs[0],mix.inputs[0]);
            if old:l.new(old,mix.inputs[1])
            else:mix.inputs[1].default_value=(*mat.diffuse_color[:3],1)
            l.new(tex.outputs['Color'],mix.inputs[2]);l.new(mix.outputs[0],bs.inputs['Base Color'])
        else:
            # Pigment colour varies very subtly with actual coat density.
            shades={'freak_orange':((.31,.025,.009,1),(.48,.060,.019,1)), 'cold_mint':((.008,.075,.086,1),(.012,.14,.15,1))}
            ramp=n.new('ShaderNodeValToRGB');ramp.color_ramp.elements[0].color=shades[theme][0];ramp.color_ramp.elements[1].color=shades[theme][1]
            l.new(noise.outputs['Fac'],ramp.inputs[0]);l.new(ramp.outputs[0],bs.inputs['Base Color'])
            bs.inputs['Metallic'].default_value=.20
        rough=n.new('ShaderNodeMapRange');rough.inputs['To Min'].default_value=.47;rough.inputs['To Max'].default_value=.61;l.new(noise.outputs['Fac'],rough.inputs['Value']);l.new(rough.outputs[0],bs.inputs['Roughness'])
        bump=n.new('ShaderNodeBump');bump.inputs['Strength'].default_value=.12;bump.inputs['Distance'].default_value=.0015
        previous=next((x.from_socket for x in bs.inputs['Normal'].links),None)
        if previous:l.new(previous,bump.inputs['Normal'])
        l.new(fine.outputs['Fac'],bump.inputs['Height']);l.new(bump.outputs[0],bs.inputs['Normal'])
