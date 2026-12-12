import gzip, struct, sys, os
def head(path, label):
    try:
        data = gzip.open(path,'rb').read(64) if path.endswith('.gz') else open(path,'rb').read(64)
    except Exception as e:
        print(label, "ERR", e); return
    c0, c1 = struct.unpack('<II', data[0:8])
    tsz, fl, rs, te, oi, ei = struct.unpack('<IIQQQQ', data[8:48])
    print("%-28s code0=0x%08x code1=0x%08x  text_off=%d image_size=%d  flags=0x%x" % (label, c0, c1, tsz, ei, fl))
O=r"E:\dandelion-6.12\out"
head(os.path.join(O,"official-unpack","kernel"), "official(38.63MB)")
head(os.path.join(O,"Image-419n24.gz"), "ours 4.19 neutron")
head(os.path.join(O,"Image-419verify.gz"), "ours 4.19 clang18")
head(os.path.join(O,"Image-v5.gz") if os.path.exists(os.path.join(O,"Image-v5.gz")) else os.path.join(O,"Image.gz"), "ours 6.12")
