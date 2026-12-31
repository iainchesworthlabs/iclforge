import subprocess, re, os, glob, sys, platform
print('PROCESSOR', platform.processor(), os.environ.get('VCToolsVersion'), flush=True)
B = 'build/config-windows-msvc'
T = subprocess.run(['ninja','-C',B,'-t','targets','all'],capture_output=True,text=True).stdout
exe = re.search(r'^(\S*iclforge-app-media-tests\.exe):', T, re.M).group(1)
cmds = subprocess.run(['ninja','-C',B,'-t','commands',exe],capture_output=True,text=True).stdout.splitlines()
subprocess.run(['ninja','-C',B,'-d','keeprsp',exe]); 
def sh(c, **k):
    return subprocess.run(c, cwd=B, shell=True, capture_output=True, text=True, errors='replace', **k)
test = 'index_ac3 refuses what scan() refuses'
work = os.path.abspath(os.path.join(B, 'apps/shared/media/tests'))
def run(tag):
    r = subprocess.run([os.path.abspath(os.path.join(B,exe)), test], cwd=work, capture_output=True, text=True, errors='replace')
    print(f'### {tag}: exit {r.returncode & 0xffffffff:#x}', flush=True); print(r.stdout[-600:], r.stderr[-300:], flush=True)
    return r.returncode
run('as CI builds it')
want = {'test': r'app-media-tests\.dir\S*test_coded_stream\.cpp\.obj', 'coded': r'app-media-tests\.dir\S*src\S*coded_stream\.cpp\.obj', 'elementary': r'iclforge_ac3\S*elementary\.cpp\.obj'}
comp = {}
for k,p in want.items():
    for c in cmds:
        if re.search(r'/Fo\s*"?\S*'+p, c): comp[k]=c; break
print({k: v[:900] for k,v in comp.items()}, flush=True)
def relink():
    os.remove(os.path.join(B,exe))
    for lib in glob.glob(B+'/**/iclforge_ac3*.lib', recursive=True): pass
def build(k, extra):
    r = sh(comp[k] + ' ' + extra)
    if r.returncode: print(k, 'COMPILE', r.stdout[-1500:], r.stderr[-500:])
def link(extra=''):
    libs = [c for c in cmds if 'lib.exe' in c.lower() and 'iclforge_ac3' in c]
    for c in libs: 
        r=sh(c); 
        if r.returncode: print('LIB', r.stdout[-600:])
    r = sh('del bin\\iclforge-app-media-tests.exe') if not extra else None
    r = sh(cmds[-1].replace('/INCREMENTAL:NO','/INCREMENTAL:NO '+extra) )
    if r.returncode: print('LINK', r.stdout[-1500:])
sys.path.insert(0,os.path.dirname(__file__)); import variants
src=open(variants.S,encoding='utf-8').read()
for tag,text in variants.make(src).items():
    open(variants.S,'w',encoding='utf-8',newline='\n').write(text); build('coded',''); link(); run(tag)
open(variants.S,'w',encoding='utf-8',newline='\n').write(src)
r=sh(comp['coded']+' /FA'); link(); run('as before again')
asm=glob.glob(B+'/coded_stream*.asm'); print(asm)
if asm:
    t=open(asm[0],errors='replace').read(); a=t.find('index_ac3@apps@iclforge@@YA'); a=t.find('PROC',a); b=t.find('ENDP',a); print('ASM BEGIN'); print(t[a-200:b]); print('ASM END')
