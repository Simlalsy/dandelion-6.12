from pathlib import Path
import shutil
p=Path('/root/src/t201-dandelion-738/drivers/staging/mtk-ion-compat/mtk_ion_compat.c')
bak=Path('/root/mtk_ion_compat.c.before-t203-wbread')
if not bak.exists(): shutil.copyfile(p,bak)
s=p.read_text()
old='''\tprot = vma->vm_page_prot;
\tif (!buffer->cached)
\t\tprot = pgprot_writecombine(prot);
\tvma->vm_page_prot = prot;
'''
new='''\tprot = vma->vm_page_prot;
\t/*
\t * t203: vncserver's read-only 720x1600 display readback aliases are mapped
\t * write-back.  Reading WC memory from the four A53 clusters tops out near
\t * 100 MB/s per core; the caller brackets reads with DMA_BUF_IOCTL_SYNC and
\t * mic_begin_cpu_access invalidates the GPU-written lines.  All other
\t * uncached mappings and every writable mapping keep stock WC attributes.
\t */
\tif (!buffer->cached && buffer->len == 4710400 &&
\t    !(vma->vm_flags & VM_WRITE) && strcmp(current->comm, "vncserver") == 0) {
\t\tpr_info_once("mtk_ion_compat: t203 cached read-only vncserver alias len=%zu\\n", buffer->len);
\t} else if (!buffer->cached) {
\t\tprot = pgprot_writecombine(prot);
\t}
\tvma->vm_page_prot = prot;
'''
assert s.count(old)==1, s.count(old)
s=s.replace(old,new,1)
old2='''\t/* Uncached buffers are only ever mapped write-combined. */
\tif (!buffer->cached)
\t\treturn 0;

\tmutex_lock(&buffer->lock);
'''
new2='''\t/* t203: also invalidate explicit cached read-only aliases of uncached buffers. */
\tmutex_lock(&buffer->lock);
'''
assert s.count(old2)==1, s.count(old2)
s=s.replace(old2,new2,1)
p.write_text(s)
print('patched mtk_ion_compat.c, backup',bak)
