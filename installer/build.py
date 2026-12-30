# build.py <library folder> <output folder> [<patched game>] [--two-files] [--linux] [--small]: compiles the launcher and the installer and packs the files for it (a zip) into one Setup.exe.
# From the library folder: d3drm.dll, subtitans.dll. From the patched game: hd (with the pictures of the launcher in hd/launcher) and lang/ru, or what it has of them. pictures.py takes hd out of a published Setup.exe. Without it only the patch goes in, nothing of the game.
# Without lang/ru only the list of the Russian files goes in (files/russian.txt), and the installer takes them from the player's own 1C disc.
# --two-files keeps the zip beside the program (remaster.dat), which starts faster: see Installer.cs.
# --linux makes Setup-linux.run as well: the same zip behind linux.py, which Python starts like a program.
# --small makes the same once more without hd and ru (Setup-small.exe, Setup-linux-small.run), out of the very same programs.
import sys,os,re,glob,zipfile,hashlib,subprocess,shutil,tempfile
args=[os.path.abspath(a) for a in sys.argv[1:] if not a.startswith('--')]; game=args[2] if len(args)>2 else None; isSingle='--two-files' not in sys.argv
lib,out=args[:2]; here=os.path.dirname(os.path.abspath(__file__)); tmp=out+'/parts'
shutil.rmtree(tmp,ignore_errors=True); os.makedirs(tmp)
def put(part,path,src=None,text=None):
    to=os.path.join(tmp,part,path); os.makedirs(os.path.dirname(to),exist_ok=True)
    if text is not None: open(to,'w',encoding='utf-8',newline='').write(text)
    else:
        try: os.link(src,to)       # same disk: no second copy of the big files
        except OSError: shutil.copyfile(src,to)
for f in ('d3drm.dll','subtitans.dll'): put('core',f,os.path.join(lib,f))
def compile(source,exe,*refs):
    os.makedirs(os.path.dirname(exe),exist_ok=True)
    r=subprocess.run([r'C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe','/nologo','/target:winexe','/optimize','/warnaserror','/utf8output','/codepage:65001','/win32manifest:'+here+r'\app.manifest','/win32icon:'+os.path.join(here,r'files\icon.ico'),'/out:'+exe,*[f'/r:System{x}.dll' for x in ('','.Core','.Drawing','.Windows.Forms',*refs)],os.path.join(here,source)],capture_output=True)
    sys.stdout.write(r.stdout.decode('utf-8','replace').replace('\r','')); assert r.returncode==0
compile('Launcher.cs',os.path.join(tmp,'core','Submarine Titans Remaster.exe'))
put('core','remaster/SubTitans-LICENSE.txt',os.path.join(here,'files/SubTitans-LICENSE.txt'))
put('core','subtitans.ini',os.path.join(here,'files/subtitans.ini'))
for f in ('sprites','land','interface','pictures') if game and os.path.isdir(f'{game}/hd') else (): put('hd',f'hd/{f}.hdp',f'{game}/hd/{f}.hdp')
for f in glob.glob(f'{game}/hd/launcher/*.jpg') if game else (): put('hd','hd/launcher/'+os.path.basename(f),f)   # title-en, title-ru, cockpit: 16:9
for d,_,fs in os.walk(f'{game}/lang/ru') if game else ():
    for f in fs: put('ru',os.path.relpath(os.path.join(d,f),f'{game}/lang/ru'),os.path.join(d,f))
rows=[]
for part in ('core','hd','ru'):
    for d,_,fs in os.walk(os.path.join(tmp,part)):
        for f in sorted(fs):
            p=os.path.join(d,f); rows.append((part,hashlib.file_digest(open(p,'rb'),'sha256').hexdigest(),os.path.getsize(p),os.path.relpath(p,os.path.join(tmp,part)).replace('/','\\')))
russian=[('ru',*l.split('\t')) for l in open(os.path.join(here,'files/russian.txt'),encoding='utf-8').read().splitlines()]
program=tmp+'/Setup.exe'; compile('Installer.cs',program,'.Management','.IO.Compression')
def pack(name,big):       # big: which of the parts hd and ru go in
    listed=[r for r in rows if r[0]=='core' or r[0] in big]+([] if 'ru' in big else russian)
    open(tmp+'/files.txt','w',encoding='utf-8',newline='').write(''.join('\t'.join(map(str,r))+'\n' for r in listed))
    zipf=out+'/remaster.dat'; z7=lambda *a: subprocess.run([r'C:\Program Files\7-Zip\7z.exe','a','-tzip','-mm=Deflate','-mx=7','-mcu=on','-bso0','-bsp0',zipf,*a],cwd=tmp,check=True)   # -mcu: names in UTF-8
    if os.path.exists(zipf): os.remove(zipf)
    if big:                # The big files hardly ever change: packed once and kept in the temporary folder as long as their list is the same
        key=hashlib.sha256(''.join(str(r) for r in listed if r[0]!='core').encode()).hexdigest()[:16]; kept=os.path.join(tempfile.gettempdir(),f'st-remaster-{key}.zip')
        if os.path.exists(kept): shutil.copyfile(kept,zipf)
        else: z7(*big); shutil.copyfile(zipf,kept+'.new'); os.replace(kept+'.new',kept)
    z7('files.txt','core')
    exe=f'{out}/Setup{name}.exe'; shutil.copyfile(program,exe); print(f'Setup{name}.exe: program',os.path.getsize(exe)>>10,'KB, data',os.path.getsize(zipf)>>10,'KB,',len(listed),'files')
    if '--linux' in sys.argv:
        with open(f'{out}/Setup-linux{name}.run','wb') as f, open(zipf,'rb') as z: f.write(b'#!/usr/bin/env python3\n'); shutil.copyfileobj(z,f,1<<24)
        with zipfile.ZipFile(f'{out}/Setup-linux{name}.run','a',zipfile.ZIP_DEFLATED) as z: z.write(os.path.join(here,'linux.py'),'__main__.py')
    if isSingle or name:
        start=os.path.getsize(exe)
        with open(exe,'ab') as f, open(zipf,'rb') as z: shutil.copyfileobj(z,f,1<<24); f.write(start.to_bytes(8,'little')+b'STREMAST')
        os.remove(zipf)
big=[p for p in ('hd','ru') if os.path.isdir(f'{tmp}/{p}')]
if big and '--small' in sys.argv: pack('-small',[])
pack('',big); shutil.rmtree(tmp)
