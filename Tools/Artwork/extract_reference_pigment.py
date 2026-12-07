"""Prepare continuous faceplate pigment from the approved reference photos."""
from pathlib import Path
import sys
import numpy as np
from PIL import Image,ImageDraw
from scipy.ndimage import gaussian_filter,distance_transform_edt,map_coordinates,binary_dilation
OUT=Path(__file__).parent/'theme-art'; OUT.mkdir(exist_ok=True)
themes=('street_art','j_art','freak_orange','cold_mint')
# Corresponding panel edges and controls, in the 900x300 thumbnails and R7 logical geometry.
sx=np.array([8,44,101,142,170,375,398,470,527,558,589,617,656,694,734,770,808,855,892])
dx=np.array([20,92,219,308,362,826,867,1023,1149,1215,1283,1344,1429,1514,1599,1674,1760,1868,1940])
def extract(path,theme):
    original=Image.open(path).convert('RGB'); w,h=original.size
    scale_x=w/900;scale_y=h/300
    a=np.asarray(original).astype('f')/255
    m=Image.new('L',(900,300)); d=ImageDraw.Draw(m)
    # Mask only hardware and its legends. The original exposed artwork stays in place.
    for x,y,rx,ry in [(101,152,24,26),(470,153,33,32),(808,135,17,20),(398,138,14,11),(398,166,14,12),(527,128,14,10),(558,128,14,10),(527,150,14,10),(558,150,14,10),(527,173,14,10),(558,173,14,10),(617,130,13,11),(656,130,13,11),(694,130,13,11),(734,130,13,11),(770,167,14,11),(23,122,15,11),(23,181,15,11),(876,122,15,11),(876,181,15,11)]:
        d.ellipse((x-rx,y-ry,x+rx,y+ry),fill=255)
    for b in [(166,125,378,179),(54,116,82,132),(168,111,278,125),(86,174,116,185),(512,137,569,144),(512,159,569,165),(512,181,569,190),(793,114,821,123),(384,113,410,128),(384,177,410,191)]:d.rectangle(b,fill=255)
    mask=np.asarray(m.resize((w,h),Image.Resampling.NEAREST))>0
    # Logo lettering and small numeral labels: mask bright glyph pixels, not entire blocks.
    glyphs=np.zeros((h,w),bool)
    for x0,y0,x1,y1 in [(603,164,698,184),(600,139,748,149),(758,175,783,184),(67,116,95,139)]:
        X0,X1=int(x0*scale_x),int(x1*scale_x);Y0,Y1=int(y0*scale_y),int(y1*scale_y)
        patch=a[Y0:Y1,X0:X1]
        glyphs[Y0:Y1,X0:X1]=(patch.min(axis=2)>.42)&((patch.max(axis=2)-patch.min(axis=2))<.19)
    mask |= binary_dilation(glyphs,iterations=3)
    # Smooth interpolation only in occluded regions. No globally redrawn illustration.
    top,bottom=(111,193) if theme=='street_art' else ((105,197) if theme=='j_art' else (114,196))
    good=~mask
    good[:int((top+1)*scale_y)]=False;good[int((bottom-1)*scale_y):]=False
    good[:,:int(9*scale_x)]=False;good[:,int(891*scale_x):]=False
    denom=gaussian_filter(good.astype('f'),12)
    den2=gaussian_filter(good.astype('f'),55)
    for c in range(3):
        interp=gaussian_filter(a[:,:,c]*good,12)/np.maximum(denom,.001)
        wide=gaussian_filter(a[:,:,c]*good,55)/np.maximum(den2,.001)
        a[:,:,c][mask]=np.where(denom>.015,interp,wide)[mask]
    top,bottom=(111,193) if theme=='street_art' else ((105,197) if theme=='j_art' else (114,196))
    # Align landmarks rather than compressing an independently generated illustration.
    tx=np.interp(np.arange(1960)*1.,dx,sx)*scale_x
    ty=np.interp(np.arange(225)*1.,[24,200],[top,bottom])*scale_y
    yy,xx=np.meshgrid(ty,tx,indexing='ij')
    out=np.stack([map_coordinates(a[:,:,c],[yy,xx],order=1,mode='nearest') for c in range(3)],axis=-1)
    out[:24]=out[27];out[200:]=out[196]
    out[:,:20]=out[:,22:23];out[:,1940:]=out[:,1937:1938]
    Image.fromarray(np.uint8(np.clip(out,0,1)*255+.5)).save(OUT/(theme+'_reference_pigment.png'))
if __name__=='__main__':
    for t,p in zip(themes,sys.argv[1:]):extract(p,t)
