import sys,csv,statistics as st
R={}
for l in open(sys.argv[1]):
    f=l.strip().split(','); R[int(f[0])]=[float(x) for x in f[3:9]]
for a,b,name in ((3400,3465,'town left'),(4700,4745,'town diagonal'),(5310,5450,'map diagonal down'),(5480,5580,'map diagonal up')):
    for ax in (0,1):
        real=[R[n][ax] for n in range(a,b)]; shown=[R[n][ax]+R[n][4+ax] for n in range(a,b)]
        d=lambda v:[y-x for x,y in zip(v,v[1:])]
        dr,ds=d(real),d(shown)
        if max(map(abs,dr))>0: print(f'{name:18s} {"xy"[ax]}  speed {st.mean(dr):6.2f}  uneven before {st.pstdev(dr):.3f}  shown {st.pstdev(ds):.3f}  biggest change {max(abs(y-x) for x,y in zip(ds,ds[1:])):.3f}  lag {min(r-s for r,s in zip(real,shown)):.2f}..{max(r-s for r,s in zip(real,shown)):.2f}')
