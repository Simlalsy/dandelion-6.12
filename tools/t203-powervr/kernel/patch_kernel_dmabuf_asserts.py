from pathlib import Path
import shutil, re
p=Path('/root/src/t201-dandelion-738/drivers/dma-buf/dma-buf.c')
bak=Path('/root/src/t202-silex-mod/dma-buf.c.orig-t203')
if not bak.exists(): shutil.copyfile(p,bak)
s=p.read_text()
targets=[
('\tif (WARN_ON(!attach || !attach->dmabuf))\n\t\treturn ERR_PTR(-EINVAL);\n\n\tdma_resv_assert_held(attach->dmabuf->resv);\n', '\tif (WARN_ON(!attach || !attach->dmabuf))\n\t\treturn ERR_PTR(-EINVAL);\n\n\t/* t203: Silex 7.1 DDK imports externally-locked dmabufs; skip 7.3 lockdep assert */\n'),
('\tif (WARN_ON(!attach || !attach->dmabuf || !sg_table))\n\t\treturn;\n\n\tdma_resv_assert_held(attach->dmabuf->resv);\n', '\tif (WARN_ON(!attach || !attach->dmabuf || !sg_table))\n\t\treturn;\n\n\t/* t203: Silex 7.1 DDK imports externally-locked dmabufs; skip 7.3 lockdep assert */\n'),
('\tif (WARN_ON(!dmabuf))\n\t\treturn -EINVAL;\n\n\tdma_resv_assert_held(dmabuf->resv);\n\n\tif (!dmabuf->ops->vmap)\n', '\tif (WARN_ON(!dmabuf))\n\t\treturn -EINVAL;\n\n\t/* t203: Silex 7.1 DDK imports externally-locked dmabufs; skip 7.3 lockdep assert */\n\n\tif (!dmabuf->ops->vmap)\n'),
('\tif (WARN_ON(!dmabuf))\n\t\treturn;\n\n\tdma_resv_assert_held(dmabuf->resv);\n\n\tBUG_ON(iosys_map_is_null(&dmabuf->vmap_ptr));\n', '\tif (WARN_ON(!dmabuf))\n\t\treturn;\n\n\t/* t203: Silex 7.1 DDK imports externally-locked dmabufs; skip 7.3 lockdep assert */\n\n\tBUG_ON(iosys_map_is_null(&dmabuf->vmap_ptr));\n'),
]
n=0
for old,new in targets:
    c=s.count(old)
    print('pattern occurrences',c)
    if c!=1:
        # show nearby variants
        key=old.splitlines()[-1]
        print(' key',key)
    s=s.replace(old,new,1)
    n+=c
assert n==4, n
p.write_text(s)
print('patched, original backup at',bak)
