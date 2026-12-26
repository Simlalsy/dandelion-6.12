#!/usr/bin/env python3
import subprocess, pathlib
work=pathlib.Path('/root/src/t202-silex-mod')
src=work/'pvrsrvkm-silex-compat.ko'
sec=work/'this_module-0x500.bin'
subprocess.run(['llvm-objcopy','--dump-section',f'.gnu.linkonce.this_module={sec}',str(src)],check=True)
b=sec.read_bytes()
print('orig section bytes',len(b),hex(len(b)))
assert len(b)==0x500
# lockdep 7.3.8 kernel sizeof(struct module)=0x540; common prefix is 0x440 bytes, pad tail to satisfy ABI size check.
pad=b+b'\0'*(0x540-len(b))
padded=work/'this_module-0x540.bin'; padded.write_bytes(pad)
out=work/'pvrsrvkm-silex-lockdep.ko'
subprocess.run(['llvm-objcopy','--update-section',f'.gnu.linkonce.this_module={padded}',str(src),str(out)],check=True)
print('output',out,out.stat().st_size)
r=subprocess.run(['readelf','-SW',str(out)],capture_output=True,text=True,check=True)
for l in r.stdout.splitlines():
    if any(x in l for x in ['this_module','.modinfo','.rela.gnu.linkonce.this_module','.symtab']): print(l)
r=subprocess.run(['modinfo',str(out)],capture_output=True,text=True,check=True)
print('\n'.join(r.stdout.splitlines()[:10]))
r=subprocess.run(['llvm-nm','-u',str(out)],capture_output=True,text=True,check=True)
unds=[l.split()[-1] for l in r.stdout.splitlines() if l.split()]
print('undef_count',len(unds))
(work/'undef-lockdep.ko.txt').write_text('\n'.join(sorted(set(unds)))+'\n')
