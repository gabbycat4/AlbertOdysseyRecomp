import sys
# shown sprites followed by size and nearness: how fast they go, and how often they turn round
R=[]
for l in open(sys.argv[1]):
    f=l.strip().split(','); R.append((int(f[0]),[tuple(map(float,g.split())) for g in f[9:]]))
turn=fast=tot=0; where={}
for (n0,A),(n,B) in zip(R,R[1:]):
    for b in B:
        if b[4]<12: continue
        c=[a for a in A if a[4:]==b[4:] and abs(a[2]-b[0])<.06 and abs(a[3]-b[1])<.06]
        if not c: continue
        d0=c[0][2]-c[0][0]; d=b[2]-b[0]; tot+=1
        if abs(d)>=2 and abs(d0)>=2 and d*d0<0: turn+=1; where[n//50*50]=where.get(n//50*50,0)+1
print('places followed',tot,' sharp turns',turn,where)
