import sys,os,hashlib
a,b=sys.argv[1:3]
f=sorted((x for x in os.listdir(a) if x.startswith('shot-')),key=lambda x:int(x[5:-4]))
d=[x[5:-4] for x in f if open(a+'/'+x,'rb').read()!=open(b+'/'+x,'rb').read()]
print(len(f),'pictures,',len(d),'different',d[:30])
