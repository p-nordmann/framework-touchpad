#!/usr/bin/python3
"""Local user settings and portable exports for Framework Touchpad."""
from pathlib import Path
import sys, os, shutil, tempfile, time, subprocess, hashlib, fcntl, configparser, math, ctypes as c
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
import fwcurve as fw

CFG=fw.SOURCE
DIR=CFG.parent
PREV=DIR/'previous.ini'
PERSONAL=DIR/'personal.ini'
GENTLE=(HERE/'gentle.ini').read_bytes()
WSF=fw.CONFIG/'wayland-scroll-factor/config'
ERR=(ValueError, KeyError, OSError, configparser.Error, subprocess.SubprocessError, OverflowError)
def read(p):
    return p.read_bytes() if p.exists() else b''

def parse(data):
    step,pts=fw.parse_curve(data.decode('utf-8-sig'))
    lib=c.CDLL('libinput.so.10')
    create=lib.libinput_config_accel_create
    create.restype=c.c_void_p
    obj=create(4)
    if not obj: raise ValueError('Custom profiles unavailable in libinput.')
    try:
        if lib.libinput_config_accel_set_points(c.c_void_p(obj),1,c.c_double(step),
                c.c_size_t(len(pts)),(c.c_double*len(pts))(*pts)):
            raise ValueError('libinput rejected the points.')
    finally:
        lib.libinput_config_accel_destroy(c.c_void_p(obj))
    return step,pts

def encode(curve):
    step,pts=curve
    return ('[Motion]\nStep='+str(step)+'\nPoints='+';'.join(map(str,pts))+';\n').encode()
def valid(data):
    try: return parse(data)
    except ERR: return None
def digest(data):
    return hashlib.sha256(data).hexdigest()

def command(*args,timeout=30):
    r=subprocess.run(args,capture_output=True,text=True,timeout=timeout)
    if r.returncode:
        raise ValueError((r.stderr or r.stdout or 'Command failed').strip()[-550:])
    return r.stdout.strip()

def apply():
    if not fw.SCRIPT.is_file():
        raise ValueError('Use Set up first, then sign out and back in.')
    out=command('/usr/bin/python3','-I',fw.SCRIPT,'apply')
    if 'libinput accepted this curve' not in out and 'native curve saved and verified' not in out:
        raise ValueError('No confirmation from the desktop. '+out.split('\n')[-1])
    return out.split('\n')[-1]

def replace(data,revision=None):
    before=read(CFG)
    if revision and revision!=digest(before): raise ValueError('Curve changed elsewhere. Reload before applying.')
    next_curve=parse(data)
    old=valid(before)
    if next_curve==old: return apply()
    if CFG.is_symlink(): raise ValueError('curve.ini is a symbolic link. Edit the target directly.')
    if before and not old: fw.write(DIR/('unreadable-'+digest(before)[:12]+'.ini'),before)
    undo_before=read(PREV)
    if old: fw.write(PREV,before)
    try:
        fw.write(CFG,encode(next_curve))
        return apply()
    except Exception as exc:
        if before: fw.write(CFG,before)
        else: CFG.unlink(missing_ok=True)
        if old:
            if undo_before: fw.write(PREV,undo_before)
            else: PREV.unlink(missing_ok=True)
            try: apply()
            except ERR: raise ValueError(str(exc)+' Previous file restored. Live state unconfirmed.') from exc
        raise

def session():
    try:
        _,pid,maps=fw.active_shell()
        wsf='libwsf_preload.so' in maps
        if fw.native_available() and fw.major()>=51:
            return 'native',wsf
        if str(fw.LIB)+' (deleted)' in maps: return 'login',wsf
        if str(fw.LIB) in maps:
            report=read(fw.RESULT).decode().split()
            curve=valid(read(CFG))
            if curve and report==[str(pid),fw.packet(*curve)[:16].decode(),'accepted']:
                return 'active',wsf
            return 'loaded',wsf
        return ('login' if fw.dropins() else 'setup'),wsf
    except ERR: return 'unknown',False

def scroll_source():
    mode,external=session()
    if external: return 'wsf'
    if mode in ('active','loaded') and read(fw.LIB)==read(HERE/'bridge.so') and fw.LIB.exists():
        try:
            if any(str(fw.LIB)+' (deleted)' in row for row in fw.active_shell()[2].splitlines()):
                return 'off'
        except ERR: return 'off'
        return 'bridge'
    return 'off'

def factor(src):
    if src=='bridge': return float(read(fw.SCROLL) or b'1.0')
    if src!='wsf': return None
    d={}
    for line in read(WSF).decode().splitlines():
        k,sep,v=line.partition('=')
        if sep: d[k.strip()]=v.split('#')[0].strip()
    v=d.get('scroll_vertical_factor',d.get('factor'))
    return float(v) if v else None

def scale(value):
    v=float(value)
    if not 0.1<=v<=2: raise ValueError('Choose a vertical factor between 0.10 and 2.00.')
    src=scroll_source()
    if src=='wsf':
        exe=Path.home()/'.local/bin/wsf'
        if not exe.is_file(): exe=shutil.which('wsf')
        if not exe: raise ValueError('WSF is loaded but the wsf command is missing.')
        command(exe,'set','--scroll-vertical',format(v,'.6g'))
        if not math.isclose(factor(src) or 0,v,abs_tol=0.00001):
            raise ValueError('WSF returned success but the saved factor could not be verified.')
        return 'Vertical factor saved in Wayland Scroll Factor.'
    if src!='bridge': raise ValueError('Set up the helper and sign back in, or use Wayland Scroll Factor.')
    before=read(fw.SCROLL)
    fw.write(fw.SCROLL,str(v)+'\n')
    try: apply()
    except Exception:
        if before: fw.write(fw.SCROLL,before)
        else: fw.SCROLL.unlink(missing_ok=True)
        try: apply()
        except ERR: pass
        raise
    return 'Vertical factor saved. Try a new two-finger scroll.'

def state():
    data=read(CFG)
    print('revision',digest(data))
    for key,raw in [('curve',data),('gentle',GENTLE),('undo',read(PREV)),('personal',read(PERSONAL))]:
        parsed=valid(raw)
        if parsed: print(key,parsed[0],*parsed[1])
    print('session',session()[0])
    src=scroll_source()
    try: v=factor(src)
    except ERR: v=None
    print('scroll',src,v if v and 0.1<=v<=2 else 0)

def setup():
    if os.getenv('XDG_SESSION_TYPE')!='wayland': raise ValueError('Run Set up inside your GNOME Wayland session.')
    if CFG.is_symlink(): raise ValueError('Refusing to replace a symbolic link. Check curve.ini.')
    if not CFG.exists():
        fw.write(CFG,encode(parse(read(PERSONAL) or GENTLE)))
    elif not valid(read(CFG)):
        damaged=read(CFG)
        fw.write(DIR/('unreadable-'+digest(damaged)[:12]+'.ini'),damaged)
        fw.write(CFG,GENTLE)
    print(command('/usr/bin/python3','-I',HERE/'fwcurve.py','install',timeout=50).split('\n')[-1])

def snapshot(folder):
    folder.mkdir(parents=True,exist_ok=True)
    data=encode(parse(read(CFG)))
    try: v=factor(scroll_source())
    except ERR: v=None
    if v and 0.10<=v<=2: data+=('[Scroll]\nVertical='+str(v)+'\n').encode()
    fw.write(folder/'personal.ini',data)
    print('Saved',folder/'personal.ini')

def restore(path):
    data=path.read_bytes()
    curve=parse(data)
    ini=configparser.ConfigParser(interpolation=None)
    ini.read_string(data.decode('utf-8-sig'))
    vertical=ini.getfloat('Scroll','Vertical',fallback=None)
    if vertical is not None and not 0.1<=vertical<=2: raise ValueError('Invalid scroll factor.')
    fw.write(PERSONAL,data)
    print(replace(encode(curve)))
    if vertical is not None:
        try: print(scale(vertical))
        except ERR as e: raise ValueError('Pointer applied. Scroll unchanged or unconfirmed. '+str(e))

def export():
    try: base=Path(command('xdg-user-dir','DOWNLOAD'))
    except ERR: base=Path.home()/'Downloads'
    if not base.is_absolute() or base==Path.home(): base=Path.home()/'Downloads'
    base.mkdir(exist_ok=True,parents=True)
    out=Path(tempfile.mkdtemp(prefix='Framework-Setup-',dir=base))
    try:
        command('bash',HERE/'pack.sh',out,timeout=60)
        snapshot(out)
    except Exception:
        shutil.rmtree(out,ignore_errors=True)
        raise
    print('Portable setup saved in '+str(out))

def main(args):
    if os.getuid()==0: raise ValueError('Run this as your desktop user.')
    act=args[0] if args else 'status'
    if act=='recipes':
        target=fw.CONFIG/'trod/recipes/framework.recipe'
        new=(HERE/'recipes/framework.recipe').read_bytes()
        if target.exists() and read(target)!=new:
            raise ValueError(f'Existing {target} differs. Keep your edits and merge manually.')
        if not target.exists(): fw.write(target,new)
        print('Recipes installed in',target)
        trod=shutil.which('trod') or Path.home()/'.local/bin/trod'
        if Path(trod).is_file():
            env=dict(os.environ,TROD_PATH=str(target.parent))
            subprocess.run([trod,'check'],env=env,check=True,timeout=20)
        else: print('Install Trod separately, then run trod check.')
        return
    if act=='state': return state()
    if act=='status': return print(command('/usr/bin/python3','-I',HERE/'fwcurve.py','status'))
    if act=='verify':
        mode,wsf=session()
        if mode=='native':
            if 'match curve.ini.' not in command('/usr/bin/python3','-I',HERE/'fwcurve.py','status'):
                raise ValueError('Native settings differ. Apply the curve.')
        elif mode!='active': raise ValueError('Pointer unconfirmed ('+mode+'). Check status or sign back in.')
        print('Pointer confirmed. Vertical scroll backend',scroll_source())
        return
    DIR.mkdir(mode=0o700,parents=True,exist_ok=True)
    with (DIR/'.editor.lock').open('a') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX)
        if act=='setup': setup()
        elif act=='disable': print(command('/usr/bin/python3','-I',HERE/'fwcurve.py','undo'))
        elif act=='save' and len(args)==3:
            nums=list(map(float,args[2].split()))
            print(replace(encode((nums[0],nums[1:])),args[1]))
        elif act=='gentle': print(replace(GENTLE))
        elif act=='undo': print(replace(PREV.read_bytes(),args[1] if len(args)>1 else None))
        elif act=='scroll' and len(args)==2: print(scale(args[1]))
        elif act=='capture' and len(args)==2: snapshot(Path(args[1]))
        elif act=='restore' and len(args)==2: restore(Path(args[1]))
        elif act=='export': export()
        else: raise ValueError('Use setup, status, verify, gentle, undo, scroll FACTOR, export, capture DIR, restore FILE or disable.')
if __name__=='__main__':
    try: main(sys.argv[1:])
    except ERR+(IndexError,) as e: sys.exit(str(e))
