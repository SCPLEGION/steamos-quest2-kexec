"""Draws frames from the finished .glb itself (not from make.py), so a broken file shows up here."""
import json, struct, sys, numpy as np
from PIL import Image, ImageDraw
b=open(sys.argv[1],'rb').read(); n=struct.unpack('<I',b[12:16])[0]; J=json.loads(b[20:20+n]); B=b[28+n:]
def acc(i):
    a=J['accessors'][i]; v=J['bufferViews'][a['bufferView']]; c={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[a['type']]
    d=np.frombuffer(B,{5126:'<f4',5123:'<u2'}[a['componentType']],a['count']*c,v['byteOffset']); return d.reshape(-1,c) if c>1 else d
an=J['animations'][0]
def frame(t,W=640,H=460,ss=2,fov=60):
    im=Image.new('RGB',(W*ss,H*ss),(0,0,0)); d=ImageDraw.Draw(im); f=W*ss/2/np.tan(np.radians(fov/2)); T=[]
    for i,nd in enumerate(J['nodes']):
        tr=np.array(nd.get('translation',[0,0,0]),float); q=np.array(nd.get('rotation',[0,0,0,1]),float)
        for c in an['channels']:
            if c['target']['node']==i:
                s=an['samplers'][c['sampler']]; x=acc(s['input']); o=acc(s['output']); v=np.array([np.interp(t,x,o[:,k]) for k in range(o.shape[1])])
                if c['target']['path']=='translation': tr=v
                else: q=v/np.linalg.norm(v)
        x,y,z,w=q; R=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
        p=J['meshes'][nd['mesh']]['primitives'][0]; P=acc(p['attributes']['POSITION'])@R.T+tr; N=acc(p['attributes']['NORMAL'])@R.T
        m=J['materials'][p['material']]; base=np.array(m['pbrMetallicRoughness']['baseColorFactor'][:3]); em=np.array(m['emissiveFactor'])
        for a in acc(p['indices']).reshape(-1,3):
            V=P[a]
            if V[:,2].max()>-0.5: continue
            c=np.clip(em+base*0.45*abs(N[a[0]][2]),0,1); c=np.where(c>.0031308,1.055*c**(1/2.4)-.055,c*12.92)
            T.append((V[:,2].mean(),[(W*ss/2+f*v[0]/-v[2],H*ss/2-f*v[1]/-v[2]) for v in V],tuple(int(k*255) for k in c)))
    for _,pt,c in sorted(T,key=lambda k:k[0]): d.polygon(pt,fill=c)
    return im.resize((W,H),Image.LANCZOS)
ts=[.6,1.0,1.35,1.8,2.3,3.2,5.1,9.4,19.9]; S=Image.new('RGB',(640*3+8,460*3+8),(60,60,60))
for k,t in enumerate(ts): S.paste(frame(t),((k%3)*644,(k//3)*464))
S.save(sys.argv[2])
