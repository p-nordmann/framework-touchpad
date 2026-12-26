"""Integration tests with an isolated home. No real desktop settings are changed."""
import os,subprocess,tempfile,shutil,struct,sys
from pathlib import Path
from unittest.mock import patch
ROOT=Path(__file__).resolve().parent
sys.path.insert(0,str(ROOT))

def check():
    import control as ctl
    import fwcurve as fw
    assert ctl.CFG.is_relative_to(Path(os.environ["HOME"]))
    ctl.DIR.mkdir(parents=True)
    curve=ctl.parse(ctl.GENTLE)
    assert curve==ctl.parse(fw.RECOVERY.encode())
    assert fw.packet(*curve)[:16]==b'28ba1b71b98287e0'
    assert len(curve[1])==34 and curve[1][3]==.31392
    for raw in [b'',b'[Curve]\nStep=0\nPoints=0;1;',b'[Motion]\nStep=1\nPoints=0;NaN;']:
        assert ctl.valid(raw) is None
    original=fw.RECOVERY.encode()
    fw.write(ctl.CFG,original)
    edited=ctl.GENTLE.replace(b'0.31392',b'0.29')
    with patch.object(ctl,'apply',return_value='OK'):
        ctl.replace(edited,ctl.digest(original))
        assert ctl.parse(ctl.read(ctl.CFG))[1][3]==.29
        try: ctl.replace(ctl.GENTLE,ctl.digest(original))
        except ValueError: pass
        else: raise AssertionError('stale edit accepted')
        ctl.main(['gentle'])
        assert ctl.parse(ctl.read(ctl.CFG))==curve
        ctl.main(['undo'])
        assert ctl.parse(ctl.read(ctl.CFG))[1][3]==.29
    before=ctl.read(ctl.CFG)
    with patch.object(ctl,'apply',side_effect=[ValueError('Rejected'), 'OK']):
        try: ctl.replace(ctl.GENTLE)
        except ValueError: pass
        else: raise AssertionError('false success')
        assert ctl.read(ctl.CFG)==before
    with patch.object(ctl,'scroll_source',return_value='bridge'),patch.object(ctl,'apply',return_value='OK'):
        ctl.scale(.25)
        ctl.snapshot(Path.cwd())
        ctl.scale(.4)
        ctl.restore(Path('personal.ini'))
        assert ctl.factor('bridge')==.25
    with patch.object(ctl,'scroll_source',return_value='wsf'):
        exe=Path.home()/'.local/bin/wsf'
        fw.write(exe,'#!/bin/sh\ntest "$1" = set && test "$2" = --scroll-vertical || exit 1\necho "scroll_vertical_factor=$3" > "$XDG_CONFIG_HOME/wayland-scroll-factor/config"\n')
        exe.chmod(0o700)
        ctl.WSF.parent.mkdir(parents=True)
        ctl.scale(.35)
        assert ctl.factor('wsf')==.35 and ctl.factor('bridge')==.25
    with patch.object(fw,'active_shell',return_value=('org.gnome.Shell@ubuntu.service',234,str(fw.LIB))),patch.object(fw,'native_available',return_value=False):
        fw.write(fw.RESULT,b'234 '+fw.packet(*fw.curve())[:16]+b' accepted\n')
        assert ctl.session()==('active',False)
        fw.write(fw.RESULT,b'235 0000 accepted\n')
        assert ctl.session()==('loaded',False)
    for args in [[],['full']]:
        subprocess.run([ROOT/'framework-touchpad','--render-test',*args],check=True)
        assert Path('graph.png').stat().st_size>1000
    assert ctl.read(ctl.CFG)==before
    print('Preset, validation, stale-edit protection, apply/undo, rollback, profile, scroll, session and chart tests passed.')

if __name__=='__main__':
    with tempfile.TemporaryDirectory() as temp:
        old=os.getcwd()
        try:
            os.chdir(temp)
            os.environ.update(HOME=temp,XDG_RUNTIME_DIR=temp,XDG_CONFIG_HOME=temp+'/.config',GSETTINGS_BACKEND='memory')
            check()
        finally: os.chdir(old)
