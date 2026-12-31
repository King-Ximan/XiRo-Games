"""Tiny software renderer for rig_xiro.py previews (orthographic, flat shaded)."""
import numpy as np
from PIL import Image
def rot_view(yaw,pitch):
    cy,sy,cp,sp_=np.cos(yaw),np.sin(yaw),np.cos(pitch),np.sin(pitch)
    Ry=np.array([[cy,0,sy],[0,1,0],[-sy,0,cy]]); Rx=np.array([[1,0,0],[0,cp,-sp_],[0,sp_,cp]])
    return Rx@Ry
def render(P,T,cols,center,size,S=500,yaw=0.0,pitch=0.0,out=None,bg=(20,20,30)):
    """Orthographic, camera looking along -Z of view space (view +Z toward viewer). cols per triangle (n,3) or per-vertex."""
    R=rot_view(yaw,pitch)
    Q=(P-center)@R.T
    u=(Q[:,0]/size+0.5)*S; v=(0.5-Q[:,1]/size)*S; z=Q[:,2]
    img=np.zeros((S,S,3),np.float64); img[:]=bg; zb=np.full((S,S),-1e9)
    tu,tv,tz=u[T],v[T],z[T]
    # cull to view
    ok=(tu.max(1)>=0)&(tu.min(1)<S)&(tv.max(1)>=0)&(tv.min(1)<S)
    idx=np.nonzero(ok)[0]
    n=np.cross(Q[T[:,1]]-Q[T[:,0]],Q[T[:,2]]-Q[T[:,0]]); nl=np.linalg.norm(n,axis=1)+1e-12; n/=nl[:,None]
    L=np.array([0.3,0.5,0.8]); L/=np.linalg.norm(L)
    shade=0.25+0.75*np.abs(n@L)
    if cols.shape[0]!=len(T): tc=cols[T].mean(1)
    else: tc=cols
    for i in idx:
        uu0,vv0=tu[i],tv[i]
        umin,umax=int(max(0,np.floor(uu0.min()))),int(min(S-1,np.ceil(uu0.max())))
        vmin,vmax=int(max(0,np.floor(vv0.min()))),int(min(S-1,np.ceil(vv0.max())))
        if umin>umax or vmin>vmax: continue
        d=(vv0[1]-vv0[2])*(uu0[0]-uu0[2])+(uu0[2]-uu0[1])*(vv0[0]-vv0[2])
        if abs(d)<1e-12: continue
        gu,gv=np.meshgrid(np.arange(umin,umax+1)+.5,np.arange(vmin,vmax+1)+.5)
        w0=((vv0[1]-vv0[2])*(gu-uu0[2])+(uu0[2]-uu0[1])*(gv-vv0[2]))/d
        w1=((vv0[2]-vv0[0])*(gu-uu0[2])+(uu0[0]-uu0[2])*(gv-vv0[2]))/d
        w2=1-w0-w1
        mk=(w0>=-1e-6)&(w1>=-1e-6)&(w2>=-1e-6)
        if not mk.any(): continue
        zz=(w0*tz[i,0]+w1*tz[i,1]+w2*tz[i,2])[mk]
        ys,xs=np.nonzero(mk); ys=ys+vmin; xs=xs+umin
        up=zz>zb[ys,xs]
        zb[ys[up],xs[up]]=zz[up]; img[ys[up],xs[up]]=tc[i]*shade[i]
    im=Image.fromarray(np.clip(img,0,255).astype(np.uint8))
    if out: im.save(out)
    return im
def grid(ims,out,cols=3):
    w,h=ims[0].size; rows=(len(ims)+cols-1)//cols
    g=Image.new('RGB',(w*cols,h*rows))
    for k,im in enumerate(ims): g.paste(im,((k%cols)*w,(k//cols)*h))
    g.save(out)
