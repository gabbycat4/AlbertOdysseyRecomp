import subprocess,sys,os,re,statistics as st
from concurrent.futures import ThreadPoolExecutor
P=os.environ['P']; CUE=P+'/iso/Albert Odyssey - Legend of Eldean (USA) (RE).cue'
state,first,keys,seeds,lim=sys.argv[1],int(sys.argv[2]),sys.argv[3].split('/'),int(sys.argv[4]),int(sys.argv[5])
def one(a):
    k,s=a; t=first+s*37; sc=[]
    for i in range(lim//90): sc.append(f'{t+i*90}:{keys[i%len(keys)]}')
    d=f'en/{os.path.basename(state)}{k}_{s}'; os.makedirs(d,exist_ok=True); open(d+'/in.txt','w').write(','.join(sc))
    p=subprocess.Popen(['aob/saturn','--cue',CUE,'--out',d,'--headless','--load-state',state,'--few-battles',str(k),'--input','@'+d+'/in.txt','--vblanks',str(t+lim)],stderr=subprocess.PIPE,stdout=subprocess.DEVNULL,text=True)
    r=None
    for l in p.stderr:
        m=re.match(r'\[\s*([\d.]+) M\] overlay \d+: BATTLE',l)
        if m: r=float(m[1])*59.94-t; p.kill(); break
    p.wait(); return r
for k in map(int,sys.argv[6].split(',')):
    with ThreadPoolExecutor(2) as ex: R=list(ex.map(one,[(k,s) for s in range(seeds)]))
    g=[x for x in R if x]; print('few',k,'battles',len(g),'of',len(R),'mean %.0f fields = %.0f s'%(st.mean(g),st.mean(g)/59.94) if g else '', [round(x) for x in g],flush=True)
