"""QEMU independent Notes persistence smoke test; uses only build/notes-verified/test-system.img.
Prepare that disk as an isolated copy, and the exact build in notes-verified/esp.
Never point this test at a user's system VDI.
"""
import json,pathlib,shutil,struct,subprocess,time,zlib
root=pathlib.Path(__file__).resolve().parents[1]/'build'/'notes-verified'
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
def phase(update):
    label='update' if update else 'standalone'
    vars=root/(label+'-vars.fd');shutil.copyfile(qemu/'share/edk2-i386-vars.fd',vars)
    log=root/(label+'-serial.log')
    args=[str(qemu/'qemu-system-x86_64.exe'),'-machine','pc','-cpu','max','-m','512M',
        '-drive',f'if=pflash,format=raw,readonly=on,file={qemu / "share/edk2-x86_64-code.fd"}',
        '-drive',f'if=pflash,format=raw,file={vars}',
        '-display','none','-serial',f'file:{log}','-qmp','stdio','-net','none','-no-reboot']
    if update:
        args+=['-drive',f'if=none,id=source,format=raw,snapshot=on,file=fat:{root / "esp"}',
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
            note='my independent note'
            command('run notes');wait('IPC connected')
            if update:
                for c in note:key('spc' if c==' ' else c)
                key('backspace');key('e');key('f6')
                wait('FILES: saved user-note.txt')
                time.sleep(.7)
            else:
                wait(note)
                time.sleep(.5)
            call('screendump',filename=str(root/'notes-shot.ppm'))
            png(root/'notes-shot.ppm',out/('yaai-user-notes-'+label+'.png'))
            if not update:
                for c in ' discard':key('spc' if c==' ' else c)
                key('esc');wait('Esc again to discard')
            key('esc');wait('Notes closed.');wait('APP EXIT CODE 0')
            command('cat user-note.txt')
            wait('cat user-note.txt\n'+note+'\nYAAI >')
            key('f4');wait('DESKTOP: Files opened')
            print(label.upper()+' NOTES PASSED: edit/save/reopen; persisted text verified; desktop responds.',flush=True)
            print(log.read_text(errors='replace')[-2200:],flush=True)
        finally:
            if p.poll() is None:
                try:call('quit')
                except (OSError,RuntimeError):p.terminate()
                p.wait(timeout=10)
phase(True)
phase(False)

