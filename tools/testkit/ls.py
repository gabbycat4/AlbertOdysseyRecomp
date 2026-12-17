import sys
for f in sys.argv[1:]:
    d=open(f,'rb').read();p=0;print(f[-45:])
    while p<len(d):
        h=d[p:p+32];n=int.from_bytes(h[28:32],'little');b=d[p+32:p+32+n];print('  ',h[:12],h[12:23],int.from_bytes(h[24:28],'little'),n,b[:40].hex());p+=32+n
