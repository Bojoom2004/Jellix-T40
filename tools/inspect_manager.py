#!/usr/bin/env python3
import urllib.request, zlib, struct, json, hashlib
URL = "https://raw.githubusercontent.com/Bojoom2004/Jellix-So/main/manager.app"
OLD = b"/mnt/diska/apps/launcher/launcher.app\0"
NEW = b"/mnt/card/jellix/launcher.app\0"
data = urllib.request.urlopen(URL, timeout=30).read()
print("file_size", len(data), "sha256", hashlib.sha256(data).hexdigest())
print("elf_header", data[:52].hex())
print("elf", struct.unpack_from("<16sHHIIIIIHHHHHH", data, 0)[1:])
found=[]
for off in range(len(data)-2):
    if data[off] == 0x78 and data[off+1] in (0x01,0x5e,0x9c,0xda):
        try:
            d=zlib.decompressobj()
            out=d.decompress(data[off:])+d.flush()
            consumed=len(data[off:])-len(d.unused_data)
            if len(out)>0:
                item={"offset":off,"consumed":consumed,"output_size":len(out),
                      "eof":d.eof,"unused":len(d.unused_data),
                      "old_offsets":[i for i in range(len(out)) if out.startswith(OLD,i)],
                      "sha256":hashlib.sha256(out).hexdigest(),
                      "head":out[:16].hex()}
                found.append(item)
        except zlib.error:
            pass
print("zlib_streams", json.dumps(found, indent=2))
