import struct,sys
P,a,b=sys.argv[1],int(sys.argv[2]),int(sys.argv[3])
def lst(n):
    d=open(f'{P}/dump-{n}.bin','rb').read(); w=lambda a:struct.unpack('>H',d[a:a+2])[0]; s=lambda a:struct.unpack('>h',d[a:a+2])[0]
    r=d[-0x200:]; rw=lambda o:struct.unpack('>H',r[o:o+2])[0]
    cam=((rw(0x70)&0x7ff)+(rw(0x72)>>8)/256,(rw(0x74)&0x7ff)+(rw(0x76)>>8)/256)
    a=0;out=[];ret=0
    for k in range(300):
        c=w(a); j=c>>12&7
        if c&0x8000: break
        if not j&4:
            if c&15>=12: break
            if c&15>=0xC: break
            if (c&15)<8:
                xs=[s(a+12+i*4) for i in range(4)];ys=[s(a+14+i*4) for i in range(4)]
                if (c&15)==0: xs=[xs[0],xs[0]+(w(a+10)>>8&63)*8-1];ys=[ys[0],ys[0]+(w(a+10)&255)-1]
                out.append((c&15,w(a+4),w(a+6),w(a+8),min(xs),min(ys),max(xs)-min(xs)+1,max(ys)-min(ys)+1))
        l=w(a+2)*8
        if j&3==0:a+=32
        elif j&3==1:a=l
        elif j&3==2:ret=a+32;a=l
        else:a=ret
    return cam,out
for n in range(a,b):
    cam,o=lst(n)
    print(n,'cam %.3f %.3f |'%cam,' '.join('%04X/%04X:%d,%d %dx%d'%(q[2],q[3],q[4],q[5],q[6],q[7]) for q in o[:int(sys.argv[4])]))
