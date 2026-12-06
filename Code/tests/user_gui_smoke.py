"""QEMU independent Notes persistence smoke test; uses only build/gui-apps-verified/test-system.img.
Prepare that disk as an isolated copy, and the exact build in gui-apps-verified/esp.
Never point this test at a user's system VDI.
"""
import json,pathlib,shutil,struct,subprocess,time,zlib
root=pathlib.Path(__file__).resolve().parents[1]/'build'/'gui-apps-verified'
disk=root/'test-system.img'
assert disk.is_file() and (root/'esp/EFI/YAAI/notes.elf').is_file()
out=pathlib.Path(r'G:\Custom OS\YAAI screenshots');out.mkdir(exist_ok=True)
qemu=pathlib.Path(r'C:\Program Files\qemu')
def png(ppm,dest):
    with ppm.open('rb') as f:
        assert f.readline().strip()==b'P6'
        line=f.readline()
        while line.startswith(b'#'):line=f.readline()
        w,h=map(int,line.split());assert f.readline().strip()==b'255';data=f.read()
    def chunk(t,b):return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
    rows=b''.join(b'\0'+data[y*w*3:(y+1)*w*3] for y in range(h))
    dest.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(rows))+chunk(b'IEND',b''))
def phase(label):
    update=label!='standalone'
    source=root.parent/'notes-verified'/'esp' if label=='legacy' else root/'esp'
    vars=root/(label+'-vars.fd');shutil.copyfile(qemu/'share/edk2-i386-vars.fd',vars)
    log=root/(label+'-serial.log')
    args=[str(qemu/'qemu-system-x86_64.exe'),'-machine','pc','-cpu','max','-m','512M',
        '-drive',f'if=pflash,format=raw,readonly=on,file={qemu / "share/edk2-x86_64-code.fd"}',
        '-drive',f'if=pflash,format=raw,file={vars}',
        '-display','none','-serial',f'file:{log}','-qmp','stdio','-net','none','-no-reboot']
    if update:
        args+=['-drive',f'if=none,id=source,format=raw,snapshot=on,file=fat:{source}',
               '-device','ide-hd,drive=source,bus=ide.0,unit=0,bootindex=1']
    args+=['-drive',f'if=none,id=system,format=raw,file={disk}',
           '-device',f'ide-hd,drive=system,bus=ide.0,unit={1 if update else 0},bootindex={2 if update else 1}']
    with (root/(label+'-error.log')).open('w') as err:
        p=subprocess.Popen(args,cwd=root,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=err,text=True,bufsize=1)
        def read():
            line=p.stdout.readline()
            if not line:raise RuntimeError((root/(label+'-error.log')).read_text())
            return json.loads(line)
        def call(name,**kw):
            p.stdin.write(json.dumps({'execute':name,'arguments':kw})+'\n');p.stdin.flush()
            while True:
                msg=read()
                if 'error' in msg:raise RuntimeError(str(msg))
                if 'return' in msg:return msg['return']
        def key(k):
            call('human-monitor-command',**{'command-line':'sendkey '+k+' 60'});time.sleep(.12)
        def wait(marker,seconds=50):
            end=time.monotonic()+seconds
            while time.monotonic()<end:
                if log.exists() and marker in log.read_text(errors='replace').replace('\r',''):return
                time.sleep(.2)
            raise RuntimeError('Missing '+marker+'\n'+log.read_text(errors='replace')[-2000:])
        def command(text):
            for c in text:key('spc' if c==' ' else 'dot' if c=='.' else 'minus' if c=='-' else c)
            key('ret')
        try:
            read();call('qmp_capabilities')
            if update:
                wait('EXISTING INSTALLATION');key('1');key('ret')
            wait('DESKTOP: modern UI ready',60)
            wait('FILES: system data partition mounted')
            key('f1');wait('DESKTOP: Terminal opened')
            if label=='legacy':
                command('run notes');wait('IPC connected')
                for c in 'legacy note':key('spc' if c==' ' else c)
                key('f6');wait('FILES: saved user-note.txt')
                key('esc');wait('APP EXIT CODE 0')
                print('LEGACY NOTES SEEDED on isolated disk.',flush=True)
                return
            command('run notes');wait('WINDOW: independent app opened')
            time.sleep(.8)
            pos=[960,540]
            def mouse(x,y):
                while pos!=[x,y]:
                    dx=max(-100,min(100,x-pos[0]));dy=max(-100,min(100,y-pos[1]))
                    call('input-send-event',events=[
                        {'type':'rel','data':{'axis':'x','value':dx}},
                        {'type':'rel','data':{'axis':'y','value':dy}}])
                    pos[0]+=dx;pos[1]+=dy;time.sleep(.08)
            def click(x,y):
                mouse(x,y)
                time.sleep(.6)
                call('human-monitor-command',**{'command-line':'mouse_button 1'})
                time.sleep(.9)
                call('human-monitor-command',**{'command-line':'mouse_button 0'})
                time.sleep(.8)
            def shot(name):
                call('screendump',filename=str(root/'gui-shot.ppm'))
                png(root/'gui-shot.ppm',out/(name+'.png'))
            if update:
                for c in ' updated':key('spc' if c==' ' else c)
                click(726,199);shot('yaai-graphical-notes-debug');wait('FILES: saved user-note.txt')
                shot('yaai-graphical-notes')
                click(618,199);key('esc') # Escape cancels Open, without closing the app.
                click(618,199)
                for i in range(13):key('backspace')
                for c in 'user-note.txt':key('minus' if c=='-' else 'dot' if c=='.' else c)
                shot('yaai-graphical-notes-open')
                key('ret');time.sleep(.5)
                # Maximize then restore, and minimize/Alt+Tab back to the independent app.
                click(1319,129);shot('yaai-graphical-notes-maximized')
                click(1849,25)
                click(1283,129);key('alt-tab');time.sleep(.5)
                for c in ' discard':key('spc' if c==' ' else c)
                click(1355,129);shot('yaai-graphical-notes-unsaved')
                click(864,323) # Cancel.
                click(1355,129)
                click(738,323) # Discard.
            else:
                shot('yaai-graphical-notes-standalone')
                click(1355,129)
            wait('WINDOW: app exited; surface released')
            key('f1');command('cat user-note.txt')
            wait('cat user-note.txt\nlegacy note updated\nYAAI >')
            key('f4');wait('DESKTOP: Files opened')
            print(label.upper()+' GUI NOTES PASSED: separate window, real buttons/events, persistence and preserved saved text.',flush=True)
            print(log.read_text(errors='replace')[-1700:],flush=True)
        finally:
            if p.poll() is None:
                try:call('quit')
                except (OSError,RuntimeError):p.terminate()
                p.wait(timeout=10)
if __name__=='__main__':
    phase('legacy')
    phase('update')
    phase('standalone')


