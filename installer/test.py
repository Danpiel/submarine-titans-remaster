# test.py <case> <Setup.exe> <original game> <folder with a copy of it> [<1C disc>]: one case of installing and removing. Prints what differs from the original at the end.
import sys,os,re,time,hashlib,subprocess,shutil
case,exe,orig,d=sys.argv[1:5]; disc=sys.argv[5] if len(sys.argv)>5 else ''; d=os.path.abspath(d); orig=os.path.abspath(orig)
if os.path.exists(orig+'/subtitans.ini') or (case in ('update','old','add') and not os.path.exists(d+'/subtitans.ini')): sys.exit('The original comes first, then the folder with the copy: everything in the second one is changed')
def run(*a,kill=None):
    p=subprocess.Popen([exe,*a],stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    if kill is not None:
        time.sleep(kill)
        if p.poll() is None: p.kill(); print(f'  killed after {kill} s, the last step:',p.communicate()[0].decode().strip().split('\n')[-1]); return
        print('  was done before the kill')
    o=p.communicate()[0].decode().strip(); print('  code',p.returncode,'|',o.replace('\n',' | ')); return p.returncode
def files(r): return {os.path.relpath(os.path.join(a,f),r):hashlib.file_digest(open(os.path.join(a,f),'rb'),'md5').hexdigest() for a,_,fs in os.walk(r) for f in fs}
def dirs(r): return {os.path.relpath(os.path.join(a,x),r) for a,ds,_ in os.walk(r) for x in ds}
def ini(**k):
    p=d+'/subtitans.ini'; t=open(p,encoding='utf-8').read()
    for n,v in k.items(): t=re.sub(rf'(?m)^{n}=.*$',f'{n}={v}',t)
    open(p,'w',encoding='utf-8',newline='').write(t)
def show(): print('  settings',dict(re.findall(r'(?m)^(Width|HdSprites|NativeResolution|SkipVideos)=(.*)$',open(d+'/subtitans.ini',encoding='utf-8').read())),'language',lang())
def lang():
    h=lambda p: hashlib.md5(open(p,'rb').read()).digest() if os.path.exists(p) else None
    m='/ST_String.dll'; return next((c for c in ('ru','en') if h(d+f'/lang/{c}'+m)==h(d+m)),'original')
def same(what):
    a,b=files(orig),files(d); x=sorted(k for k in a.keys()|b.keys() if a.get(k)!=b.get(k)); y=dirs(orig)^dirs(d); print('  ',what,': the same as the original,' if not x and not y else 'DIFFERENT',len(b),'files',x[:8],sorted(y)[:8])
N=('--no-shortcuts','--no-directplay'); print(case)
if case=='update':      # the user has changed settings and language: installing again keeps them
    ini(Width=1280,Height=720,SkipVideos='true',NativeResolution='false'); shutil.copytree(d+'/lang/en',d,dirs_exist_ok=True); open(d+'/subtitans.log','w').write('x'); show(); run('--install',d,*N); show(); run('--remove',d); same('removed')
if case=='old':         # version 1.1.0 is there, which had scripts and shortcuts to them: they go, the settings stay
    look=lambda: sorted(f for f in os.listdir(d) if f.endswith(('.ps1','.lnk')) or f.startswith('Submarine Titans')); print('  before',look()); ini(Width=1280,Height=720,SkipVideos='true',HdSprites='false'); show()
    run('--install',d,*N); show(); print('  after',look()); run('--install',d,*N); print('  once more',look()); run('--remove',d); same('removed')
if case=='add':         # first without graphics and Russian, then with them
    show(); run('--install',d,*N); show(); run('--remove',d); same('removed'); print('  again:',end=''); run('--remove',d)
if case=='locked':      # another program holds a file of the game
    import ctypes; k=ctypes.WinDLL('kernel32'); k.CreateFileW.restype=ctypes.c_void_p; h=k.CreateFileW(d+'\\data\\TASKS.DKD',0x80000000,1,None,3,0,None); run('--install',d,*N); k.CloseHandle(ctypes.c_void_p(h)); same('after the failure'); run('--install',d,*N); show(); run('--remove',d); same('removed')
if case=='killed':      # power cut at several moments, then taking back or going on
    for s in (.35,.7,1.2,3,8,14):
        run('--install',d,*N,kill=s); st=os.path.exists(d+'/remaster/files.txt'); print('  list of changes there:',st)
        if st: run('--remove',d); same('removed')
        else: x=files(d); a=files(orig); print('   game untouched:',all(x.get(k)==v for k,v in a.items()),'left:',sorted(set(x)-set(a))[:3])
    run('--install',d,*N,kill=10); run('--install',d,*N); show()
    b=files(d); print('   lost backup:',end=''); os.rename(d+'/remaster/backup/system/inter.DKD',d+'/x'); run('--remove',d); c=files(d); c.pop('x'); b.pop(r'remaster\backup\system\inter.DKD'); print('   nothing touched:',b==c); os.rename(d+'/x',d+'/remaster/backup/system/inter.DKD'); run('--remove',d); same('removed')
if case in ('disc','baddisc'):   # an installer without the Russian files
    listed=[l.split('\t') for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'files/russian.txt'),encoding='utf-8').read().splitlines()]
    sha=lambda p: hashlib.file_digest(open(p,'rb'),'sha256').hexdigest() if os.path.exists(p) else None
    def russian(): print('   Russian files in place:',sum(sha(f'{d}/lang/ru/{k}')==h==sha(f'{d}/{k}') for h,_,k,_ in listed),'of',len(listed))
if case=='disc':        # first English, then Russian from the disc, then an update without the disc
    wrong='C:/Windows'; run('--install',d,'--no-ru',*N); show(); run('--install',d,'--disc',wrong,*N); show(); run('--install',d,'--disc',disc,*N); show(); russian()
    print('  without the disc:',end=''); run('--install',d,'--disc',wrong,*N); russian()
    os.remove(d+'/lang/ru/video/title.bik'); print('  a file is lost, no disc:',end=''); run('--install',d,'--disc',wrong,*N); print('  with it:',end=''); run('--install',d,'--disc',disc,*N); russian(); run('--remove',d); same('removed')
if case=='baddisc':     # a folder with the files of the disc, one of them damaged: nothing may stay
    x=d+'-disc'
    for _,_,_,k in listed: os.makedirs(os.path.dirname(f'{x}/{k}'),exist_ok=True); shutil.copyfile(f'{disc}/{k}',f'{x}/{k}')
    p=x+'/video/Title.bik'
    def flip():
        with open(p,'r+b') as f: f.seek(1000000); b=f.read(1); f.seek(1000000); f.write(bytes([b[0]^1]))
    flip(); run('--install',d,'--disc',x,*N); same('after the failure'); flip()
    for s in (1,2):
        run('--install',d,'--disc',x,*N,kill=s)
        if os.path.exists(d+'/remaster/files.txt'): run('--remove',d)
        same('removed')
    run('--install',d,'--disc',x,*N); show(); russian(); run('--remove',d); same('removed'); shutil.rmtree(x)
