import sys,collections
W=[]
for l in open(sys.argv[1]):
    f=l.strip().split(','); c=tuple(map(float,f[3:9])); S=[tuple(map(float,g.split())) for g in f[9:]]
    W.append((int(f[0]),(c[0],c[1]),[(s[2]+c[0]+c[4],s[3]+c[1]+c[5],s[4],s[5]) for s in S]))
def has(L,p,e): return any(q[2:]==p[2:] and abs(q[0]-p[0])<e and abs(q[1]-p[1])<e for q in L)
n=0; ex=collections.Counter(); stood=0
for i in range(1,len(W)-4):
    a,b=W[i-1],W[i]
    for p in a[2]:
        if not has(W[max(0,i-2)][2],p,.15): continue      # it stood before
        if has(b[2],p,.3): stood+=1; continue
        if any(has(W[i+k][2],p,.3) for k in (1,2,3,4)) : n+=1; ex[p[2:]]+=1
print('stood',stood,'TREMBLES',n,dict(ex.most_common(5)))
