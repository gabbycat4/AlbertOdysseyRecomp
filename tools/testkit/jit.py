import sys
# things that stand on the ground: shown place in the world, per field; where does it move by itself?
R=[]
for l in open(sys.argv[1]):
    f=l.strip().split(','); n=int(f[0]); cam=(float(f[3]),float(f[4])); lag=(float(f[7]),float(f[8]))
    S=[[float(x) for x in g.split()] for g in f[9:]]
    R.append((n,f[1],cam,lag,S))
door=[]
for n,ok,cam,lag,S in R:
    for s in S:
        if s[4]==48 and s[5]==48:
            door.append((n,s[2]+cam[0]+lag[0], s[3]+cam[1]+lag[1], s[2],s[3],cam[0],cam[1],lag[0],lag[1]))
print(len(door))
big=[(b[0],round(b[1]-a[1],3),round(b[2]-a[2],3)) for a,b in zip(door,door[1:]) if b[0]==a[0]+1 and (abs(b[1]-a[1])>.15 or abs(b[2]-a[2])>.15)]
print(len(big),big[:60])
for d in door:
    if big and big[0][0]-3<=d[0]<=big[0][0]+14: print([round(x,3) for x in d])
