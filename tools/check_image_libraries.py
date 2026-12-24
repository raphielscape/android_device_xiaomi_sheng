#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check that the image has every library that its programs and libraries need, and no 32-bit ARM file.

The build does not find a missing library of a stock file: the file is copied, and the service fails
on the device. Usage: check_image_libraries.py out/target/product/sheng
"""
import os,struct,sys,collections
P=sys.argv[1].rstrip('/')
# Not loaded by the linker of Android: programs of the DSP, and a sound engine with its own loader.
OTHER_LOADER=('/rfsa/','/sheng-histen/')
def elf(f):
    try: d=open(f,'rb').read()
    except OSError: return None
    if d[:4]!=b'\x7fELF': return None
    b64=d[4]==2;u=lambda o,s:struct.unpack_from('<'+s,d,o)
    ph,n,es=(u(32,'Q')[0],u(56,'H')[0],u(54,'H')[0]) if b64 else (u(28,'I')[0],u(44,'H')[0],u(42,'H')[0])
    seg=[];dyn=None
    for i in range(n):
        o=ph+i*es
        t=u(o,'I')[0]
        off,va,fs=(u(o+8,'Q')[0],u(o+16,'Q')[0],u(o+32,'Q')[0]) if b64 else (u(o+4,'I')[0],u(o+8,'I')[0],u(o+16,'I')[0])
        if t==1: seg.append((va,off,fs))
        if t==2: dyn=(off,fs)
    if not dyn: return b64,[]
    need,stro=[],None;st=16 if b64 else 8
    for o in range(dyn[0],dyn[0]+dyn[1],st):
        a,v=u(o,'QQ' if b64 else 'II')
        if a==0: break
        if a==1: need.append(v)
        if a==5: stro=v
    if stro is None: return b64,[]
    for va,off,fs in seg:
        if va<=stro<va+fs: stro=stro-va+off;break
    return b64,[d[stro+x:d.index(b'\0',stro+x)].decode() for x in need]
def arm32(f):
    with open(f,'rb') as h: d=h.read(20)
    return d[:5]==b'\x7fELF\x01' and d[18:20]==b'\x28\0'
have={True:set(),False:set()};files=[];old=[]
for r in ('system','system_ext','vendor','odm','product'):
    for dp,_,fn in os.walk(P+'/'+r):
        for f in fn:
            p=dp+'/'+f
            if '/lib64' in dp: have[True].add(f)
            elif '/lib' in dp: have[False].add(f)
            if os.path.islink(p) or not os.path.isfile(p): continue
            if r in('vendor','odm','system_ext'): files.append(p)
            if '/firmware/' not in p and arm32(p): old.append(p[len(P)+1:])
for b in (True,False): have[b]|={'libc.so','libm.so','libdl.so','libdl_android.so','liblog.so','libneuralnetworks.so','libnativeloader.so','libnativehelper.so','libandroid_runtime_lazy.so','libicuuc.so','libicui18n.so','libicu.so','libsigchain.so','libart.so','libstatssocket.so','libstatspull.so','libaaudio.so','libaptX_encoder.so','libvndksupport.so'}
miss=collections.defaultdict(list)
for p in files:
    if any(x in p for x in OTHER_LOADER): continue
    e=elf(p)
    if e:
        for l in e[1]:
            if l not in have[e[0]]: miss[(l,'64' if e[0] else '32')].append(p[len(P)+1:])
print(len(files),'files checked,',len(miss),'libraries missing')
for (l,b),v in sorted(miss.items(),key=lambda i:-len(i[1])): print(f'{l} ({b}): {len(v)}',v[:4])
print(len(old),'32-bit ARM files in a 64-bit image',old[:4])
sys.exit(1 if miss or old else 0)
