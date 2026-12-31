"""Runs a program under the Windows debug API; at a fatal exception prints its codes and the stack's return addresses, named from the link map."""
import ctypes as C, ctypes.wintypes as W, struct, sys, re, os, bisect
k = C.WinDLL('kernel32', use_last_error=True)
class SI(C.Structure): _fields_=[('cb',W.DWORD),('a',C.c_void_p*3),('b',W.DWORD*8),('c',W.WORD*2),('d',C.c_void_p),('h',W.HANDLE*3)]
class PI(C.Structure): _fields_=[('hp',W.HANDLE),('ht',W.HANDLE),('pid',W.DWORD),('tid',W.DWORD)]
def trace(cmd, cwd, mapfile):
    syms=[]
    base=0x140000000
    for l in open(mapfile,errors='replace'):
        m=re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s',l)
        if m: syms.append((int(m[2],16)-base,m[1]))
    syms.sort(); keys=[s[0] for s in syms]
    si=SI(); si.cb=C.sizeof(si); pi=PI()
    assert k.CreateProcessW(None,C.create_unicode_buffer(cmd),None,None,False,1,None,cwd,C.byref(si),C.byref(pi)), C.get_last_error()
    ev=C.create_string_buffer(256); image=0; first=True; threads={}
    k.ReadProcessMemory.argtypes=[W.HANDLE,C.c_void_p,C.c_void_p,C.c_size_t,C.POINTER(C.c_size_t)]
    k.GetThreadContext.argtypes=[W.HANDLE,C.c_void_p]
    while k.WaitForDebugEvent(ev,120000):
        code,pid,tid=struct.unpack_from('<III',ev.raw,0); status=0x10002
        if code==3:
            hf,hp,ht,b=struct.unpack_from('<QQQQ',ev.raw,16); image=b; threads[tid]=ht; proc=hp
        elif code==2: threads[tid]=struct.unpack_from('<Q',ev.raw,16)[0]
        elif code==5: print('exit',hex(struct.unpack_from('<I',ev.raw,16)[0])); return
        elif code==1:
            x,fl,rec,addr,n=struct.unpack_from('<IIQQI',ev.raw,16); info=struct.unpack_from('<6Q',ev.raw,48)
            chance=struct.unpack_from('<I',ev.raw,16+152)[0]
            if x==0x80000003 and first: first=False
            else:
                status=0x80010001
                print('exception',hex(x),'address',hex(addr),'image',hex(image),'parameters',[hex(i) for i in info[:min(n,6)]],'first' if chance else 'second',flush=True)
                if x in (0xC0000409,0xC0000005) or not chance:
                    buf=C.create_string_buffer(1232+16); at=(C.addressof(buf)+15)&~15
                    C.memmove(at+0x30,struct.pack('<I',0x10001F),4)
                    k.GetThreadContext(threads[tid],at); raw=C.string_at(at,1232)
                    regs=struct.unpack_from('<17Q',raw,0x78); print('registers rax rcx rdx rbx rsp rbp rsi rdi r8-r15 rip',[hex(r) for r in regs])
                    st=C.create_string_buffer(8*6000); got=C.c_size_t()
                    k.ReadProcessMemory(proc,regs[4],st,len(st),C.byref(got))
                    def name(v):
                        i=bisect.bisect_right(keys,v-image)-1
                        return f'{syms[i][1][:190]}+{v-image-syms[i][0]:#x}' if i>=0 and v-image<keys[-1]+65536 else None
                    print('rip',name(regs[16]))
                    shown=0
                    for i in range(got.value//8):
                        v=struct.unpack_from('<Q',st.raw,8*i)[0]
                        if image<=v<image+keys[-1]:
                            nm=name(v)
                            if nm and shown<60: print(f'  {8*i:#x} {nm}'); shown+=1
                    k.TerminateProcess(proc,1); 
        k.ContinueDebugEvent(pid,tid,status)
