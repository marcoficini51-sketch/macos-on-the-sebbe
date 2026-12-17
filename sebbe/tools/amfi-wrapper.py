import struct,sys
d=open(sys.argv[1],'rb').read()
def cmds(off):
    ncmds=struct.unpack_from('<I',d,off+16)[0]; p=off+32
    for _ in range(ncmds):
        c,sz=struct.unpack_from('<II',d,p); yield c,p; p+=sz
ent=None
for c,p in cmds(0):
    if c==0x80000035:  # LC_FILESET_ENTRY
        va,fo,no=struct.unpack_from('<QQI',d,p+8)
        name=d[p+no:d.index(b'\0',p+no)].decode()
        if name=='com.apple.driver.AppleMobileFileIntegrity': ent=fo
print('amfi macho at',hex(ent))
for c,p in cmds(ent):
    if c==2:
        so,ns,stro,strs=struct.unpack_from('<IIII',d,p+8)
        for i in range(ns):
            sx,ty,se,de,val=struct.unpack_from('<IBBHQ',d,so+16*i)
            n=d[stro+sx:d.index(b'\0',stro+sx)].decode('latin1')
            if 'initializeAppleMobileFileIntegrity' in n or 'early_security' in n.lower() or n.endswith('_realmain') :
                print(hex(val),n)
T=0xfffffe0008644248
for c,p in cmds(ent):
    if c==0x19:
        nm=d[p+8:p+24].rstrip(b'\0').decode(); va,vs,fo,fs=struct.unpack_from('<QQQQ',d,p+24)
        if nm!='__TEXT_EXEC': continue
        for o in range(0,fs,4):
            w=struct.unpack_from('<I',d,fo+o)[0]
            if (w>>26)==0x25:
                imm=w&0x3ffffff
                if imm&0x2000000: imm-=1<<26
                if va+o+imm*4==T:
                    ws=[struct.unpack_from('<I',d,fo+o+4*k)[0] for k in range(-4,5)]
                    print('BL at',hex(va+o),' '.join('%08x'%x for x in ws))
