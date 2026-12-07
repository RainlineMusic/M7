"""Raster reference extraction and physically separate paint maps.
Pass the four approved reference images in order: street, Japanese, orange, mint.
"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw
import numpy as np
from scipy.ndimage import gaussian_filter, distance_transform_edt, zoom
W,H=5880,675
OUT=Path(__file__).parent/'theme-art'; OUT.mkdir(exist_ok=True)
def save(a,p):
    Image.fromarray(np.uint8(np.clip(a,0,1)*255+.5)).save(p)
def field(rng,h,w,dy,dx):
    a=rng.random((dy,dx)).astype('f')
    return np.asarray(Image.fromarray(a).resize((w,h),Image.Resampling.BICUBIC))
def extract(path,theme):
    # Coordinates measured on 900px reference thumbnails. Crop only face.
    original=Image.open(path).convert('RGB'); raw=original.resize((900,300),Image.Resampling.LANCZOS)
    box=(8,111,892,193) if theme=='street_art' else (4,105,897,197)
    mask=Image.new('L',raw.size); d=ImageDraw.Draw(mask)
    # Remove every control, its contact shadow, the display, the rack holes and printed legends.
    for x,y,rx,ry in [(101,152,25,29),(470,153,34,35),(808,135,19,22),(398,138,15,12),(398,166,15,15),(527,128,16,10),(558,128,16,10),(527,150,16,10),(558,150,16,10),(527,173,16,12),(558,173,16,12),(617,130,15,13),(656,130,15,13),(694,130,15,13),(734,130,15,13),(770,167,16,15),(23,122,15,12),(23,181,15,12),(876,122,15,12),(876,181,15,12)]:
        d.ellipse((x-rx,y-ry,x+rx,y+ry),fill=255)
    for b in [(166,125,378,179),(54,116,83,132),(168,111,278,124),(87,174,115,185),(603,164,698,185),(512,137,569,144),(512,159,569,165),(512,181,569,190),(793,114,821,123),(384,113,410,128),(384,177,410,191)]:d.rectangle(b,fill=255)
    # Fill holes from nearby authentic pigment, with low-frequency interpolation
    # and small real-paint patches. The display-sized void uses dark paint since
    # the physical R7 display obscures most of it.
    a=np.asarray(original).astype('f')/255;m=np.asarray(mask.resize(original.size,Image.Resampling.NEAREST))>0
    good=~m; idx=distance_transform_edt(m,return_distances=False,return_indices=True)
    nearest=a[idx[0],idx[1]]
    for c in range(3):
        numerator=gaussian_filter(a[:,:,c]*good,12);denominator=gaussian_filter(good.astype('f'),12)
        nearest[:,:,c]=np.where(denominator>.02,numerator/np.maximum(denominator,.001),nearest[:,:,c])
    a[m]=nearest[m]
    crop=Image.fromarray(np.uint8(a*255)).crop(tuple(round(v*(original.width/900 if i%2==0 else original.height/300)) for i,v in enumerate(box)))
    # Fit the real housing footprint, including the outer ears.
    out=Image.new('RGB',(1960,225),(28,28,28));out.paste(crop.resize((1920,176),Image.Resampling.LANCZOS),(20,24))
    return np.asarray(out.resize((W,H),Image.Resampling.LANCZOS)).astype('f')/255
def maps(theme,ref,iteration):
    rng=np.random.default_rng(22);h,w=H,W
    broad=field(rng,h,w,5,35);medium=field(rng,h,w,25,180);fine=rng.random((h,w),dtype=np.float32)
    y,x=np.mgrid[:h,:w]; edge=np.minimum(abs(y-72),abs(y-600)); edge=np.minimum(edge,np.min([abs(x-p*3) for p in (20,92,308,933,1283,1868,1940)],axis=0))
    wear=np.clip((1-edge/12),0,1)*np.clip((medium-.57)*4,0,1)*(.25+.75*fine)
    wear*=.6 if iteration==1 else .85
    coverage=np.clip(.92+.25*(broad-.5)+.12*(medium-.5)-.35*np.maximum(0,.35-broad),0,1)
    if iteration>=4:
        refimg=Image.open(OUT/(theme+'_reference_pigment.png')).convert('RGB').resize((w,h),Image.Resampling.LANCZOS)
        rgb=np.asarray(refimg).astype('f')/255
        if theme in ('street_art','j_art'):
            # Original brushwork, registration to the hardware landmarks.
            color=np.clip(rgb*1.04,0,1)
            coverage=np.ones((h,w),dtype='f')*.99
        elif theme=='freak_orange':
            # Chroma calibrated from the original saturated orange-red coating.
            red=rgb[:,:,0]; paint=np.clip((red-.12)/.57,0,1)
            coverage=np.clip(paint**1.6,0,1)
            val=np.clip(red/.77,.5,1.2)
            color=np.stack([np.clip(.75*val,0,1),.048*val,.004*val],axis=-1)
        else:
            strength=np.maximum(rgb[:,:,1],rgb[:,:,2])
            coverage=np.clip((strength-.10)/.19,0,1)**1.45
            vivid=np.clip((rgb[:,:,1]-.20)/.34,0,1)
            color=np.stack([.004+.006*vivid,.17+.37*vivid,.215+.33*vivid],axis=-1)
    elif theme in ('street_art','j_art'):
        if iteration==1:
            color=extract(ref,theme)
        else:
            atlas=Image.open(OUT/'reference_atlas.png').convert('RGB')
            mid=atlas.height//2
            art=atlas.crop((3,3,atlas.width-3,mid-3) if theme=='street_art' else (3,mid+3,atlas.width-3,atlas.height-3))
            # Preserve the entire composition, fit to the physical face and extend to cover lid.
            if iteration>=3:
                core=np.asarray(art.resize((1920*3,176*3),Image.Resampling.LANCZOS))
                fit=Image.fromarray(np.pad(core,((72,H-72-core.shape[0]),(60,60),(0,0)),mode='edge'))
            else:fit=art.resize((W,H),Image.Resampling.LANCZOS)
            color=np.asarray(fit).astype('f')/255
            if iteration>=3:
                # Keep silkscreen contrast readable, softly darken pigment behind labels.
                protect=np.zeros((h,w),dtype='f')
                for x0,y0,x1,y1 in [(120,36,185,80),(365,31,735,57),(1315,158,1540,198),(1120,72,1245,195),(1320,82,1620,104),(1650,168,1710,198),(1730,27,1790,54)]:
                    protect[y0*3:y1*3,x0*3:x1*3]=1
                protect=gaussian_filter(protect,12)
                color*=1-.42*protect[:,:,None]
        # Suppress broad illumination variation while preserving pigment contrast.
        lum=color.mean(axis=2); low=gaussian_filter(lum,(18,65)); color=np.clip(color*(.85+.15*np.clip(.17/np.maximum(low,.06),.6,1.7))[:,:,None],0,1)
        coverage=np.ones((h,w),dtype='f')*.97
    else:
        v=np.clip((broad-.27)*(1.05 if iteration>=3 else 1.35)+.15*(medium-.5)+(.12 if theme=='freak_orange' and iteration>=3 else 0),0,1)
        if iteration>=3:
            v=(.62 if theme=='freak_orange' else .44)+(.38 if theme=='freak_orange' else .65)*(v-.5)
        palette=((.29,.025,.018),(1.,.12,.025)) if theme=='freak_orange' else ((.013,.075,.13),(.02,.57,.63))
        color=np.array(palette[0])[None,None,:]+v[:,:,None]*(np.array(palette[1])-np.array(palette[0]))[None,None,:]
        coverage=np.clip(.97-(.36 if iteration>=3 else .85 if iteration>=2 else .55)*np.maximum(0,.55-broad)-.25*np.maximum(0,.4-medium),0,1)
    color=np.clip(color*(.91+.17*fine[:,:,None]),0,1)
    rough=np.clip(.46+.19*medium+.08*(fine-.5)-.14*wear,0,1)
    bump=np.clip(.46+.12*(medium-.5)+.21*(fine-.5)-.16*wear,0,1)
    metallic=.10+.74*wear
    folder=OUT/theme; folder.mkdir(exist_ok=True)
    for name,a in [('base_color',color),('roughness',rough),('bump',bump),('metallic',metallic),('coverage',coverage),('edge_wear',wear)]:
        save(a,folder/(name+'.png'))
if __name__=='__main__':
    themes=('street_art','j_art','freak_orange','cold_mint')
    if len(sys.argv)==1:
        for theme in themes: maps(theme,None,4)
    else:
        for theme,ref in zip(themes,sys.argv[1:5]):maps(theme,ref,int(sys.argv[5]) if len(sys.argv)>5 else 1)
