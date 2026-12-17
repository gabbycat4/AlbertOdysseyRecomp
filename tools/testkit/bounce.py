import sys
R={}
for l in open(sys.argv[1]):
    f=l.strip().split(','); R[int(f[0])]=([float(x) for x in f[3:9]],[[float(x) for x in g.split()] for g in f[9:]])
ns=sorted(R); show=int(sys.argv[2]) if len(sys.argv)>2 else 2
tot=0; worst=[]
for ax in(0,1):
    step={n:R[n][0][ax]-R[n-1][0][ax] for n in ns if n-1 in R}
    # a stop: 6 fields without a step after one with a step
    for n in ns:
        if all(k in step for k in range(n-12,n+40)) and step[n-1]!=0 and abs(step[n-1])<4 and all(step[k]==0 for k in range(n,n+30)) and sum(abs(step[k])>0 for k in range(n-12,n))>=4:
            d=1 if sum(step[k] for k in range(n-12,n))>0 else -1
            v=[(R[k][0][4+ax]-R[k][0][2+ax])*d for k in range(n-4,n+30)]
            back=-sum(x for x in v if x<0); tot+=1; worst.append((round(back,2),n,'xy'[ax],[round(x,2) for x in v]))
worst.sort(reverse=True); print('stops',tot,'that go back by more than 0.1:',sum(w[0]>.1 for w in worst)); 
for w in worst[:show]: print(w)
