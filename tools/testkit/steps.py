import numpy as np
from PIL import Image
L=lambda n:np.array(Image.open(f'/tmp/out2/{n}.ppm').convert('RGB')).astype(int)
def shift(a,b,box,axis,R=14):
    y0,y1,x0,x1=box; best=None
    for d in range(-R,R+1):
        A=a[y0:y1,x0:x1]; B=b[y0:y1,x0+d:x1+d] if axis==0 else b[y0+d:y1+d,x0:x1]
        e=np.abs(A-B).sum()
        if best is None or e<best[0]: best=(e,d)
    return best[1]
def seq(tag,ns,gbox,pbox,axis):
    P=[L(f'{tag}-{n}-{k}') for n in ns for k in(1,2,3,4)]
    print(tag,'xy'[axis],'ground',[shift(a,b,gbox,axis) for a,b in zip(P,P[1:])],'Pike',[shift(a,b,pbox,axis) for a,b in zip(P,P[1:])])
seq('town',range(3398,3403),(600,850,100,400),(290,390,490,600),0)
for ax in(0,1): seq('diag',range(4722,4726),(600,850,100,400),(290,390,490,600),ax)
for ax in(0,1): seq('map',range(5322,5328),(500,800,100,500),(290,390,560,680),ax)
