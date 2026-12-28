#!/usr/bin/env python3
import urllib.request, zlib, struct, json, hashlib
BASE="https://raw.githubusercontent.com/Bojoom2004/Jellix-So/main/"
def get(name): return urllib.request.urlopen(BASE+name,timeout=30).read()
data=get("manager.app")
mem=get("manager.app.memimage_base_60000000.bin")
strings=get("manager.app.strings.txt")
OLD=b"/mnt/diska/apps/launcher/launcher.app\0"
print("FILE",len(data),hashlib.sha256(data).hexdigest())
h=struct.unpack_from("<16sHHIIIIIHHHHHH",data,0)
(_,typ,mach,ver,entry,phoff,shoff,flags,ehsize,phentsize,phnum,shentsize,shnum,shstrndx)=h
print("ELF",{"type":typ,"machine":mach,"entry":hex(entry),"phoff":phoff,"phentsize":phentsize,"phnum":phnum,"shoff":shoff,"shentsize":shentsize,"shnum":shnum,"shstrndx":shstrndx,"flags":hex(flags)})
ph=[]
for i in range(phnum):
 p=struct.unpack_from("<IIIIIIII",data,phoff+i*phentsize)
 ph.append(p)
 print("PH",i,{"type":hex(p[0]),"offset":hex(p[1]),"vaddr":hex(p[2]),"paddr":hex(p[3]),"filesz":hex(p[4]),"memsz":hex(p[5]),"flags":hex(p[6]),"align":hex(p[7])})
sh=[]
for i in range(shnum):
 s=struct.unpack_from("<IIIIIIIIII",data,shoff+i*shentsize);sh.append(s)
strsec=sh[shstrndx]; names=data[strsec[4]:strsec[4]+strsec[5]]
def sname(off):
 e=names.find(b"\0",off)
 return names[off:e].decode("ascii","replace") if off<len(names) else "?"
for i,s in enumerate(sh):
 name=sname(s[0]); typ,fl,addr,off,size,link,info,align,entsize=s[1:]
 raw=data[off:off+size] if off+size<=len(data) else b""
 details={"name":name,"type":hex(typ),"flags":hex(fl),"addr":hex(addr),"offset":hex(off),"size":hex(size),"link":link,"info":info,"align":align,"entsize":entsize}
 if raw[:2]==b"\x78\x9c" or (len(raw)>2 and raw[0]==0x78):
  try:
   d=zlib.decompressobj(); out=d.decompress(raw)+d.flush()
   details.update({"zlib_out":len(out),"zlib_eof":d.eof,"zlib_consumed":len(raw)-len(d.unused_data),"target":[j for j in range(len(out)) if out.startswith(OLD,j)],"out_sha":hashlib.sha256(out).hexdigest()})
  except Exception as e: details["zlib_error"]=str(e)
 print("SH",i,json.dumps(details))
print("MEM",len(mem),hashlib.sha256(mem).hexdigest(),"target", [i for i in range(len(mem)) if mem.startswith(OLD,i)])
print("STRINGS",strings.decode("utf-8","replace")[:2000])

print("BCompr table raw",data[0xa588:0xa5c8].hex())
print("BCompr table u32", [hex(x) for x in struct.unpack_from("<16I",data,0xa588)])
print("Checksum raw",data[0xa5c8:0xa5d0].hex(),"u32",[hex(x) for x in struct.unpack_from("<2I",data,0xa5c8)])
print("Raw around streams",[(hex(x),data[x:x+24].hex()) for x in (0x45c,0xeba,0x16d3,0x1b62)])

import binascii
stored=struct.unpack_from("<I",data,0xa5cc)[0]
print("CRC stored",hex(stored))
for label,blob in [("raw",data),("raw_without_crc",data[:0xa5cc]+data[0xa5d0:]),("mem",mem),("mem_no_bss",mem[:0x3034]),("first_load",mem[:0x2838]),("concat_blocks",b"".join(zlib.decompress(data[o:o+c]) for a,o,u,c in struct.iter_unpack("<4I",data[0xa588:0xa5c8]))),("all_data",data[0x80:0x28b8])]:
 print("CRC",label,hex(zlib.crc32(blob)&0xffffffff), "sum",hex(sum(blob)&0xffffffff))

from pathlib import Path
import zipfile,io
parts=[Path(x) for x in ("toolchain_T40.zip.part00","toolchain_T40.zip.part01","toolchain_T40.zip.part02")]
if all(p.exists() for p in parts):
 archive=b"".join(p.read_bytes() for p in parts)
 print("T40_ARCHIVE_BYTES",len(archive))
 zf=zipfile.ZipFile(io.BytesIO(archive))
 matches=[n for n in zf.namelist() if "t40m.py" in n.lower() or "pack" in n.lower() or "compress" in n.lower()]
 print("PACK_FILES",matches[:100])
 for n in matches:
  if n.lower().endswith((".py",".c",".h",".sh")):
   txt=zf.read(n).decode("utf-8","replace")
   if any(k in txt.lower() for k in ("bcompr","acrc","__chksum","zlib.compress")):
    print("SOURCE_MATCH",n)
    lines=txt.splitlines()
    for i,line in enumerate(lines):
     if any(k in line.lower() for k in ("bcompr","acrc","__chksum","zlib.compress")):
      print("\n".join(f"{j+1}: {lines[j]}" for j in range(max(0,i-3),min(len(lines),i+5))))

zf=zipfile.ZipFile(io.BytesIO(archive))
for n in zf.namelist():
 try:
  raw=zf.read(n)
 except Exception:
  continue
 if any(k in raw for k in (b"__bcomprtab",b"ACRC",b"zlib.compress",b"crc32")):
  print("ARCHIVE_STRING_HIT",n)
  if n.lower().endswith((".py",".sh",".c",".h",".txt")):
   txt=raw.decode("utf-8","replace").splitlines()
   for i,line in enumerate(txt):
    if any(k in line.lower() for k in ("bcompr","acrc","zlib","crc32","checksum","compress")):
     print("\n".join(f"{j+1}: {txt[j]}" for j in range(max(0,i-2),min(len(txt),i+4))))

blocks=[(a,o,u,c,zlib.decompress(data[o:o+c])) for a,o,u,c in struct.iter_unpack("<4I",data[0xa588:0xa5c8])]
compressed=b"".join(data[o:o+c] for a,o,u,c,_ in blocks)
expanded=b"".join(x[4] for x in blocks)
candidates=[
 ("compressed_blocks",compressed),("all_sections",data[0x80:0xa5c8]),
 ("mem_plus_bss",mem+bytes(0x34c0-len(mem))),
 ("mem_plus_0x1000",mem+bytes(0x1000)),
 ("block3",blocks[2][4]),("text1",blocks[0][4]+blocks[1][4]+blocks[2][4]),
 ("data",blocks[3][4]),("compressed3",data[blocks[2][1]:blocks[2][1]+blocks[2][3]]),
 ("elf_without_debug",data[:0x1b8c]+data[0xa588:0xa5c8]),
 ("raw_zero_crc",data[:0xa5cc]+bytes(4)),
 ("raw_zero_checksum",data[:0xa5c8]+b"ACRC"+bytes(4))]
for label,blob in candidates:
 print("CRC_CANDIDATE",label,hex(zlib.crc32(blob)&0xffffffff),hex(sum(blob)&0xffffffff),len(blob))

def crc_mpeg(blob):
 c=0xffffffff
 for b in blob:
  c ^= b<<24
  for _ in range(8):
   c=((c<<1)^0x04c11db7)&0xffffffff if c&0x80000000 else (c<<1)&0xffffffff
 return c
def crc_ref(blob,poly=0xedb88320,init=0xffffffff,xor=0xffffffff):
 c=init
 for b in blob:
  c ^= b
  for _ in range(8): c=(c>>1)^poly if c&1 else c>>1
 return c^xor
crc_inputs=[("raw_pre_tag",data[:0xa5c8]),("raw_with_tag",data[:0xa5cc]),("raw_full",data),("mem",mem),("mem_bss",mem+bytes(0x34c0-len(mem))),("expanded",expanded),("compressed",compressed),("text",blocks[0][4]+blocks[1][4]+blocks[2][4]),("text_addr",struct.pack("<I",0x60000000)+blocks[0][4]+blocks[1][4]+blocks[2][4]),("mem_addr",struct.pack("<I",0x60000000)+mem),("table",data[0xa588:0xa5c8]),("raw_load",data[0x80:0x28b8])]
for label,blob in crc_inputs:
 print("CRC_VARIANTS",label,"mpeg",hex(crc_mpeg(blob)),"crc32c",hex(crc_ref(blob,0x82f63b78)),"jam",hex(crc_ref(blob,xor=0)))

def crc_mpeg2(blob,init=0xffffffff,xor=0):
 c=init
 for b in blob:
  c ^= b<<24
  for _ in range(8):
   c=((c<<1)^0x04c11db7)&0xffffffff if c&0x80000000 else (c<<1)&0xffffffff
 return c^xor
variants=[]
for label,blob in crc_inputs:
 for init in (0,0xffffffff):
  for xor in (0,0xffffffff):
   variants.append((f"{label}:ref_init{init:08x}_xor{xor:08x}",crc_ref(blob,0xedb88320,init,xor)))
   variants.append((f"{label}:mpeg_init{init:08x}_xor{xor:08x}",crc_mpeg2(blob,init,xor)))
for label,value in variants:
 if value==stored: print("CRC_MATCH",label,hex(value))
print("CRC_VARIANT_EXAMPLES",[(x,hex(v)) for x,v in variants[:16]])

try:
 zraw=get("manager.app.zip")
 zobj=zipfile.ZipFile(io.BytesIO(zraw))
 print("MANAGER_ZIP",len(zraw),[(x.filename,x.file_size,x.compress_size,x.compress_type) for x in zobj.infolist()])
 for x in zobj.infolist():
  if x.filename.endswith("manager.app"):
   inner=zobj.read(x);print("ZIP_INNER_MANAGER",len(inner),hashlib.sha256(inner).hexdigest(),"same",inner==data,"header",inner[:32].hex())
except Exception as e: print("MANAGER_ZIP_ERROR",repr(e))
