# Glacier ice for the ice_cliff set: clouded blue ice in soft layers, bubbles drawn up through it, a few healed cracks
import numpy as np, sys
from concurrent.futures import ThreadPoolExecutor
import OpenImageIO as oiio
N=2048; out=sys.argv[1]
fx=np.fft.fftfreq(N)*N; fy=np.fft.rfftfreq(N)*N
FX,FY=np.meshgrid(fx,fy,indexing='ij')
def noise(seed,lo,hi,slope,sx=1.0,sy=1.0):
    r=np.random.default_rng(seed)
    k=np.sqrt((FX*sx)**2+(FY*sy)**2); k[0,0]=1
    amp=np.where((k>=lo)&(k<=hi),k**(-slope),0)*np.exp(-(k/hi)**2)
    f=amp*np.exp(2j*np.pi*r.random(k.shape)); a=np.fft.irfft2(f,s=(N,N)); a-=a.mean(); return (a/a.std()).astype(np.float32)
def ss(a,b,x): t=np.clip((x-a)/(b-a),0,1); return t*t*(3-2*t)
jobs=[(1,1,24,1.6),(2,2,90,1.5,0.35,1.0),(3,1,300,1.7),(4,10,700,1.0,2.2,0.25),(5,1,40,1.8),(6,1,40,1.8),(7,2,60,1.7),(8,60,900,0.6),(9,1,12,1.2)]
with ThreadPoolExecutor(5) as ex: n=list(ex.map(lambda j:noise(*j),jobs))
cloud,layer,fine,streak,wa,wb,wc,grain,big=n
# Healed cracks: thin level lines of slow noise, only here and there
def line(a,w): 
    g=np.hypot(np.roll(a,-1,0)-np.roll(a,1,0),np.roll(a,-1,1)-np.roll(a,1,1))*0.5+1e-5
    return 1-ss(0.0,1.0,np.abs(a)/(g*w))
cr=np.maximum(line(wa+0.03*fine,2.2)*ss(0.3,1.1,wc),line(wb+0.03*fine,1.6)*ss(0.2,1.0,-wc))*ss(-0.6,0.8,cloud+fine*0.4)
milk=np.clip(0.5+0.15*cloud+0.08*layer+0.04*fine,0,1)
bub=ss(1.3,2.6,streak)*ss(0.0,1.0,layer)
deep=np.array([0.36,0.52,0.60]);pale=np.array([0.74,0.83,0.87]);white=np.array([0.9,0.94,0.96])
c=deep+(pale-deep)*milk[...,None]
c=c+(white-c)*(0.35*bub[...,None])+(white-c)*(0.45*cr[...,None])
c*=(1+0.018*grain+0.03*big)[...,None]
h=0.9*cloud+0.22*layer+0.10*fine+0.012*grain-0.10*cr
s=0.42
dx=(np.roll(h,-1,1)-np.roll(h,1,1))*s*4; dy=(np.roll(h,-1,0)-np.roll(h,1,0))*s*4
nz=1/np.sqrt(1+dx*dx+dy*dy); nm=np.stack([-dx*nz,dy*nz,nz],-1)*0.5+0.5
rough=np.clip(0.30+0.10*(1-milk)*0+0.16*ss(0.4,1.6,cloud)+0.25*cr+0.12*bub+0.02*grain,0.08,1)
def save(a,p):
    a=(np.clip(a,0,1)*255+0.5).astype(np.uint8); a=a if a.ndim==3 else a[...,None].repeat(3,2)
    o=oiio.ImageOutput.create(p); sp=oiio.ImageSpec(N,N,3,'uint8'); sp.attribute('Compression','jpeg:94'); o.open(p,sp); o.write_image(np.ascontiguousarray(a)); o.close()
save(c,out+'/ice_cliff_BaseColor.jpg'); save(nm,out+'/ice_cliff_Normal.jpg'); save(rough,out+'/ice_cliff_Roughness.jpg')
print(c.mean((0,1)), np.abs(dx).mean())
