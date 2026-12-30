# pictures.py <Setup.exe or Setup-linux.run> <folder>: takes the high resolution pictures out of a published installer, for build.py.
# They are the only thing that isn't made from this repository. files/pictures.txt says what they have to be: SHA-256, size, name.
import sys,os,hashlib,zipfile
here=os.path.dirname(os.path.abspath(__file__)); wanted=[l.split('\t') for l in open(here+'/files/pictures.txt',encoding='utf-8').read().splitlines()]
with zipfile.ZipFile(sys.argv[1]) as z:
    for sha,size,name in wanted:
        to=os.path.join(sys.argv[2],name); os.makedirs(os.path.dirname(to),exist_ok=True); h=hashlib.sha256()
        with z.open('hd/'+name) as f, open(to,'wb') as o:
            while b:=f.read(1<<22): h.update(b); o.write(b)
        if h.hexdigest()!=sha or os.path.getsize(to)!=int(size): sys.exit(name+' is not what files/pictures.txt says')
        print('as listed:',name)
