import sys
W,H=int(sys.argv[2]),int(sys.argv[3])
R=[]
for l in open(sys.argv[1]):
    f=l.strip().split(','); S=[tuple(float(x) for x in g.split()) for g in f[9:]]
    c=tuple(map(float,f[3:9]))
    for s in S:
        if s[4]==W and s[5]==H and s[1]<60: R.append((int(f[0]),s[0]+c[0]+c[2],s[2]+c[0]+c[4],c[0],c[2],c[4],s[0],s[2])); break
print(len(R))
big=0;worst=0;rev=0
for a,b in zip(R,R[1:]):
    if b[0]==a[0]+1:
        d=b[2]-a[2]; worst=max(worst,abs(d)); big+=abs(d)>.15
        j=b[1]-a[2]
        if abs(j)>.02 and '-v' in sys.argv: print('jump between fields',b[0],round(j,3))
print('moves against its wall over .15 px:',big,'worst',round(worst,3),'range',min(r[2] for r in R),max(r[2] for r in R))
if len(sys.argv)>5:
    for r in R:
        if int(sys.argv[4])<=r[0]<=int(sys.argv[5]): print(r[0],*[round(x,3) for x in r[1:]])
