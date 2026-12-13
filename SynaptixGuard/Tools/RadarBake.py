"""Bake one RF terrain for the high-detail radar, then register it for packaging.
Run from any directory: python SynaptixGuard/Tools/RadarBake.py <BSP-folder-name>
Requires Python, numpy and Pillow with DDS/BCn support; source terrain stays untouched.
"""
from pathlib import Path
import sys, os, re, struct, subprocess
import numpy as np
PROJECT=Path(__file__).resolve().parents[2]
os.chdir(PROJECT)
if len(sys.argv)!=2 or not re.fullmatch(r'[A-Za-z0-9_-]{1,63}',sys.argv[1]):
 raise SystemExit('Usage: python SynaptixGuard/Tools/RadarBake.py <map-folder-name>')
name=sys.argv[1];root=PROJECT/'RFO_AoP_415/Client/Map'/name
for suffix in ('.bsp','.r3m','.r3t'):
 if not (root/(name+suffix)).is_file():raise SystemExit(f'Missing map source: {name}{suffix}')
# Derive the shared DDS stream from the original client files; no generated key is distributed.
ref=PROJECT/'RFO_AoP_415/Client/Map/bastiellar_lotronC/bastiellar_lotronC.r3t'
plain=PROJECT/'RFO_AoP_415/Client/Map/Forrest03C/tex/sp02.DDS'
archive=ref.read_bytes();known=plain.read_bytes();count=struct.unpack_from('<I',archive,4)[0];pos=8+128*count;key=None
for i in range(count):
 rawname=archive[8+i*128:8+(i+1)*128].split(b'\0')[0].decode('latin1').replace('\\','/').split('/')[-1]
 size=struct.unpack_from('<I',archive,pos)[0];pos+=4
 if rawname.lower()==plain.name.lower() and size==len(known):
  key=(np.frombuffer(archive,dtype='u1',count=size,offset=pos)^np.frombuffer(known,dtype='u1')).tobytes();break
 pos+=size
if not key or key[:4]!=bytes.fromhex('2e804d76'):raise SystemExit('Cannot verify the client texture reference; no asset was registered.')
keypath=PROJECT/'SynaptixGuard/scratch/radar-dds-key.bin';keypath.parent.mkdir(parents=True,exist_ok=True);keypath.write_bytes(key)
env=os.environ.copy();env.pop('RADAR_MAP_ROOT',None)
subprocess.run([sys.executable,str(PROJECT/'SynaptixGuard/Tools/RadarBakeRenderer.py'),name],check=True,env=env)
out=PROJECT/'SynaptixGuard/scratch/radar-baked'; bounds=(out/(name+'.bounds')).read_text().strip();src=out/(name+'.spr')
if not src.is_file() or src.stat().st_size!=2048*2048+36:raise SystemExit('Output missing or malformed; no asset was registered.')
dest=PROJECT/'SynaptixGuard/content/client/Synaptix/Maps';dest.mkdir(parents=True,exist_ok=True);filename=name+'-radar.spr';tmp=dest/(filename+'.tmp');tmp.write_bytes(src.read_bytes());tmp.replace(dest/filename)
index=dest/'radar.index';lines=index.read_text().splitlines() if index.exists() else [];lines=[line for line in lines if line.split() and line.split()[0].lower()!=name.lower()];lines.append(f'{name} {bounds} {filename}')
tmpindex=dest/'radar.index.tmp';tmpindex.write_text('\n'.join(lines)+'\n');tmpindex.replace(index)
print('Registered',name,'in',index,'; deploy both the asset and index to the client.')
