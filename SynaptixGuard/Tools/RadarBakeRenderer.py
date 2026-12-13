from pathlib import Path
import struct, numpy as np, sys, time, io, os
from PIL import Image
stem=sys.argv[1]; root=Path(os.environ.get('RADAR_MAP_ROOT','RFO_AoP_415/Client/Map'))/stem; b=(root/(stem+'.bsp')).read_bytes(); assert struct.unpack_from('<I',b)[0]==39
entry=lambda i:struct.unpack_from('<II',b,4+i*8)
last_off,last_size=entry(52); dynamic_gap=len(b)-last_off-last_size
if dynamic_gap<0 or dynamic_gap>len(b):raise ValueError('invalid BSP dynamic data')
def array(i,dtype):
 o,s=entry(i);o+=dynamic_gap if i>=43 else 0;d=np.dtype(dtype);assert o+s<=len(b) and s%d.itemsize==0;return np.frombuffer(b,dtype=d,count=s//d.itemsize,offset=o)
verts=array(45,'<f4').reshape(-1,3);uvs=array(47,'<f4').reshape(-1,2);faces=array(49,np.dtype([('n','<u2'),('start','<u4')]));faceids=array(50,'<u4');vids=array(51,'<u4');groups=array(52,np.dtype([('attr','<u2'),('n','<u2'),('start','<u4'),('mat','<i2'),('light','<i2'),('bounds','<i2',(6,)),('pos','<f4',(3,)),('scale','<f4'),('obj','<u2')]))
t=(root/(stem+'.r3t')).read_bytes();count=struct.unpack_from('<I',t,4)[0];names=[t[8+i*128:8+(i+1)*128].split(b'\0')[0].decode('latin1').replace('\\','/').split('/')[-1] for i in range(count)]
material=(root/(stem+'.r3m')).read_bytes();num=struct.unpack_from('<I',material,4)[0];off=8;surfaces=[];layer_info=[]
for i in range(num):
 n,fl,detail,scale=struct.unpack_from('<IIif',material,off);off+=144
 if n>32 or off+n*46>len(material):raise ValueError('invalid material')
 surfaces.append(struct.unpack_from('<i',material,off+2)[0] if n else -1)
 layer_info.append([(struct.unpack_from('<i',material,off+j*46+2)[0]-1,struct.unpack_from('<I',material,off+j*46+14)[0],struct.unpack_from('<h',material,off+j*46+28)[0]/256.0) for j in range(n)])
 off+=n*46
assert off==len(material),(off,len(material))
key=np.frombuffer(Path('SynaptixGuard/scratch/radar-dds-key.bin').read_bytes(),dtype='u1'); textures=[];at=8+128*count
for name in names:
 size=struct.unpack_from('<I',t,at)[0];at+=4
 if size>len(t)-at:raise ValueError('invalid R3T entry')
 full=t[at:at+size];at+=size
 if full[:4]==b'DDS ':
  raw=full
 else:
  n=min(size,len(key))
  raw=bytes(np.frombuffer(full[:n],dtype='u1')^key[:n])+full[n:]
 try:
  im=Image.open(io.BytesIO(raw));im.load();textures.append(np.asarray(im.convert('RGBA')))
 except Exception: textures.append(None)
print('textures',len(textures),'available',sum(t is not None for t in textures),'materials',len(surfaces),flush=True)
# Build filtered levels once, so repeated terrain textures do not alias into noise.
mipmaps=[]
for a in textures:
 if a is None:mipmaps.append(None);continue
 levels=[a];im=Image.fromarray(a,'RGBA')
 while im.width>1 or im.height>1:
  im=im.resize((max(1,im.width//2),max(1,im.height//2)),Image.Resampling.BOX);levels.append(np.asarray(im))
 mipmaps.append(levels)

S=2048; no,ns=entry(2); assert ns>=48; x0,_,z0,x1,_,z1=struct.unpack_from('<6h',b,no+36); xmin,xmax,zmin,zmax=map(float,(x0,x1,z0,z1)); assert xmin<xmax and zmin<zmax; image=np.zeros((S,S,4),dtype=np.uint8);depth=np.full((S,S),-1e30,dtype=np.float32);triangles=0;skipped=0;start=__import__('time').time()
for gi,g in enumerate(groups):
 if g['attr']&0xc000 or g['obj']:continue
 m=int(g['mat']);
 if stem.lower()=='feisil_sectia' and m==22:continue  # ceiling blocks the playable interior
 surface=surfaces[m]-1 if 0<=m<len(surfaces) else -1
 tex=textures[surface] if 0<=surface<len(textures) else None
 layers=layer_info[m] if 0<=m<len(layer_info) else []
 multilayer=len(layers)>=5 and len(layers)%2==1
 if tex is None or (multilayer and any(idx<0 or idx>=len(textures) or textures[idx] is None for idx,_,_ in layers)):
  skipped+=int(g['n']);continue
 th,tw=tex.shape[:2]
 for fi in faceids[g['start']:g['start']+g['n']]:
  f=faces[fi];st=int(f['start']);n=int(f['n']);idx=vids[st:st+n]
  if n<3 or len(idx)!=n or max(idx)>=len(verts) or st+n>len(uvs):continue
  v=verts[idx]; uv=uvs[st:st+n]
  p=np.stack(((v[:,0]-xmin)/(xmax-xmin)*(S-1),(zmax-v[:,2])/(zmax-zmin)*(S-1)),axis=1)
  for j in range(1,n-1):
   ix=[0,j,j+1];p3=p[ix];h=v[ix,1];uv3=uv[ix]; x0=max(0,int(np.floor(p3[:,0].min())));x1=min(S-1,int(np.ceil(p3[:,0].max())));y0=max(0,int(np.floor(p3[:,1].min())));y1=min(S-1,int(np.ceil(p3[:,1].max())))
   if x0>x1 or y0>y1:continue
   ax,ay=p3[0];bx,by=p3[1];cx,cy=p3[2];den=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy)
   if abs(den)<1e-6:continue
   yy,xx=np.ogrid[y0:y1+1,x0:x1+1];w0=((by-cy)*(xx-cx)+(cx-bx)*(yy-cy))/den;w1=((cy-ay)*(xx-cx)+(ax-cx)*(yy-cy))/den;w2=1-w0-w1;z=w0*h[0]+w1*h[1]+w2*h[2];zview=depth[y0:y1+1,x0:x1+1];mask=(w0>=0)&(w1>=0)&(w2>=0)&(z>zview)
   if not mask.any():continue
   u=w0*uv3[0,0]+w1*uv3[1,0]+w2*uv3[2,0];vtex=w0*uv3[0,1]+w1*uv3[1,1]+w2*uv3[2,1]
   def sample(texid,flags,scale):
    levels=mipmaps[texid] if 0<=texid<len(mipmaps) else None
    if levels is None:return None
    uvscale=scale if flags&0x80 and scale>0 else 1.0
    uu=(u-.5)*uvscale+.5;vv=(vtex-.5)*uvscale+.5
    # Affine UV derivatives, in source texels per output pixel.
    p0,p1,p2=p3;du1,dv1=(uv3[1]-uv3[0])*uvscale;du2,dv2=(uv3[2]-uv3[0])*uvscale
    px1,py1=p1-p0;px2,py2=p2-p0;det=px1*py2-px2*py1
    if abs(det)<1e-10:return None
    dux=(du1*py2-du2*py1)/det;duy=(du2*px1-du1*px2)/det
    dvx=(dv1*py2-dv2*py1)/det;dvy=(dv2*px1-dv1*px2)/det
    baseh,basew=levels[0].shape[:2]
    rho=max(np.hypot(dux*basew,dvx*baseh),np.hypot(duy*basew,dvy*baseh),1.)
    lod=min(len(levels)-1,max(0,int(np.floor(np.log2(rho)))))
    tile=levels[lod];hh,ww=tile.shape[:2]
    # Bilinear repeat sampling; alpha masks are filtered with their colour.
    fx=(uu%1)*ww-.5;fy=(vv%1)*hh-.5;x0=np.floor(fx).astype(int);y0=np.floor(fy).astype(int)
    sx=(fx-x0)[:,:,None];sy=(fy-y0)[:,:,None];x0%=ww;y0%=hh;x1=(x0+1)%ww;y1=(y0+1)%hh
    return np.clip((tile[y0,x0]*(1-sx)+tile[y0,x1]*sx)*(1-sy)+(tile[y1,x0]*(1-sx)+tile[y1,x1]*sx)*sy,0,255).astype('u1')
   if multilayer:
    pixels=sample(*layers[0])
    if pixels is None:continue
    rgb=pixels[:,:,:3].astype(np.float32)
    for li in range(1,len(layers)-1,2):
     color=sample(*layers[li]);blend=sample(*layers[li+1])
     if color is None or blend is None:continue
     alpha=blend[:,:,3:4].astype(np.float32)/255.;rgb=rgb*(1-alpha)+color[:,:,:3]*alpha
    pixels=np.dstack((np.clip(rgb,0,255).astype('u1'),pixels[:,:,3]))
   else:
    tx=(np.floor((u%1)*tw).astype(int)).clip(0,tw-1);ty=(np.floor((vtex%1)*th).astype(int)).clip(0,th-1);pixels=tex[ty,tx]
   mask &= pixels[:,:,3]>127
   image[y0:y1+1,x0:x1+1][mask]=pixels[mask];zview[mask]=z[mask];triangles+=1
 if gi%100==0:print('group',gi,'triangles',triangles,'time',round(__import__('time').time()-start),flush=True)
if triangles==0 or not np.any(image[:,:,3]): raise ValueError('no visible textured geometry; refusing empty map')
out=Path('SynaptixGuard/scratch/radar-baked');out.mkdir(parents=True,exist_ok=True)
im=Image.fromarray(image,'RGBA')
if stem.lower()=='exile_land' and (root/(stem+'.ebp')).is_file():
 from RadarLandmarks import add_exile_footprints
 count=add_exile_footprints(im,root/(stem+'.ebp'),(xmin,zmin,xmax,zmax));print('projected native structure bounds',count,flush=True)
im.save(out/(stem+'.png'))
dds=out/(stem+'.dds');im.save(dds,pixel_format='DXT5');payload=dds.read_bytes()[128:]; assert len(payload)==S*S
target=out/(stem+'.spr');target.write_bytes(struct.pack('<III4s5I',1,1,1,b'DXT5',S,S,S,S,len(payload))+payload)
(out/(stem+'.bounds')).write_text(f'{int(xmin)} {int(zmin)} {int(xmax)} {int(zmax)}\n')
print('finished',triangles,'skipped faces',skipped,'seconds',round(__import__('time').time()-start),'path',target,flush=True)
