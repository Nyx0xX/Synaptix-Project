"""Optional, map-specific footprints derived from native EBP entity bounds."""
import struct
from pathlib import Path
from PIL import ImageDraw

EXILE_PREFIXES=('watch_t','hut_','arch_','c_jail','wall_','fence_','fance_')
def add_exile_footprints(image,ebp_path,bounds):
    data=Path(ebp_path).read_bytes()
    if len(data)<388 or struct.unpack_from('<I',data,0)[0]!=20:raise ValueError('unsupported EBP')
    entity_off,entity_size=struct.unpack_from('<II',data,36)
    item_off,item_size=struct.unpack_from('<II',data,220)
    if entity_size%84 or item_size%38 or entity_off+entity_size>len(data) or item_off+item_size>len(data):raise ValueError('invalid EBP sections')
    names=[]
    for i in range(entity_size//84):
        off=entity_off+i*84
        names.append(data[off+2:off+64].split(b'\0')[0].decode('latin1').replace('\\','/').split('/')[-1].lower())
    xmin,zmin,xmax,zmax=bounds;w,h=image.size;draw=ImageDraw.Draw(image);count=0
    for i in range(item_size//38):
        pos=item_off+i*38
        kind,scale,x,y,z,rx,ry,x0,y0,z0,x1,y1,z1=struct.unpack_from('<H6f6h',data,pos)
        if kind>=len(names) or not names[kind].startswith(EXILE_PREFIXES):continue
        if not(xmin<=x0<=x1<=xmax and zmin<=z0<=z1<=zmax) or x0==x1 or z0==z1:continue
        if x1-x0>1200 or z1-z0>1200:continue
        left=round((x0-xmin)/(xmax-xmin)*(w-1));right=round((x1-xmin)/(xmax-xmin)*(w-1))
        top=round((zmax-z1)/(zmax-zmin)*(h-1));bottom=round((zmax-z0)/(zmax-zmin)*(h-1))
        if names[kind].startswith(('fence_','fance_','wall_')):
            draw.rectangle((left,top,max(left,right),max(top,bottom)),fill=(125,110,77,255))
        else:
            draw.rectangle((left,top,max(left+1,right),max(top+1,bottom)),fill=(57,53,43,255),outline=(211,187,126,255),width=1)
        count+=1
    return count
