import subprocess, re, os, glob, sys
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
for k in comp:
    build(k,'/Od'); link(); run(f'{k} with /Od'); build(k,'')
for k in comp:
    build(k,'/d2SSAOptimizer-'); link(); run(f'{k} without the SSA optimizer'); build(k,'')
for k in comp: build(k,'/Z7')
link('/DEBUG /OPT:REF /OPT:ICF'); run('with symbols')
cdb = r'C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe'
r = subprocess.run([os.path.abspath(os.path.join(B,exe)),test,'-s'],cwd=work,capture_output=True,text=True,errors='replace'); print(r.stdout[-2500:]); print('cdb', os.path.exists(cdb))
if os.path.exists(cdb):
    r = subprocess.run([cdb,'-g','-G','-c','.exr -1;.lastevent;.ecxr;kn 40;r;q',os.path.abspath(os.path.join(B,exe)),test],cwd=work,capture_output=True,text=True,errors='replace',timeout=300)
    print(r.stdout[-9000:])
