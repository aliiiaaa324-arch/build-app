# put one skinned model's garments on another skinned model (same bone names after the Ara bake):
# garment vertices move from the donor's bind pose to the target's bind pose bone by bone (linear blend)
import json,struct,sys,numpy as np
tgt,don,dst=sys.argv[1],sys.argv[2],sys.argv[3]; garments=sys.argv[4].split(','); hide=set(sys.argv[5].split(',')) if len(sys.argv)>5 else set()
INFL=float(sys.argv[6]) if len(sys.argv)>6 else 0.0
MARGIN=float(sys.argv[7]) if len(sys.argv)>7 else 0.01
BODY={'Std_Skin_Body','Std_Skin_Arm','Std_Skin_Leg','Boxers'}
def load(f):
    d=open(f,'rb').read(); L=struct.unpack('<I',d[12:16])[0]; J=json.loads(d[20:20+L]); bl=struct.unpack('<I',d[20+L:24+L])[0]
    return J,bytearray(d[28+L:28+L+bl])
TJ,TB=load(tgt); DJ,DB=load(don)
CT={5120:np.int8,5121:np.uint8,5122:np.int16,5123:np.uint16,5125:np.uint32,5126:np.float32}
NC={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}
def acc(J,B,i):
    a=J['accessors'][i]; bv=J['bufferViews'][a['bufferView']]; n=NC[a['type']]; t=CT[a['componentType']]
    st=bv.get('byteStride'); off=bv.get('byteOffset',0)+a.get('byteOffset',0); isz=np.dtype(t).itemsize*n
    if st and st!=isz:
        raw=np.frombuffer(bytes(B),np.uint8,a['count']*st,off).reshape(a['count'],st)[:,:isz].copy()
        arr=raw.view(t).reshape(a['count'],n)
    else: arr=np.frombuffer(bytes(B),t,a['count']*n,off).reshape(a['count'],n).copy()
    if a.get('normalized') and t!=np.float32: arr=arr.astype(np.float32)/np.iinfo(t).max
    return arr if n>1 else arr[:,0]
def ibms(J,B): return acc(J,B,J['skins'][0]['inverseBindMatrices']).reshape(-1,4,4).transpose(0,2,1)  # column-major -> row
tnames=[TJ['nodes'][k]['name'] for k in TJ['skins'][0]['joints']]; dnames=[DJ['nodes'][k]['name'] for k in DJ['skins'][0]['joints']]
TI=ibms(TJ,TB); DI=ibms(DJ,DB); TW=np.linalg.inv(TI)
# donor joint -> target joint by name, else the nearest named ancestor
dparent={}
for i,n in enumerate(DJ['nodes']):
    for c in n.get('children',[]): dparent[c]=i
djn=DJ['skins'][0]['joints']; dmap=[]
for k,node in enumerate(djn):
    nd=node
    while True:
        nm=DJ['nodes'][nd]['name']
        if nm in tnames: dmap.append(tnames.index(nm)); break
        if nd not in dparent: dmap.append(tnames.index('Hips')); break
        nd=dparent[nd]
print('unmapped->parent:',sum(1 for k,n in enumerate(dnames) if n not in tnames))
dmesh=DJ['meshes'][0]; tmesh=TJ['meshes'][0]
def add_view(data,target=None):
    while len(TB)%4: TB.append(0)
    off=len(TB); TB.extend(data); v={'buffer':0,'byteOffset':off,'byteLength':len(data)}
    if target: v['target']=target
    TJ['bufferViews'].append(v); return len(TJ['bufferViews'])-1
def add_acc(arr,ctype,typ,target=None,minmax=False):
    bv=add_view(np.ascontiguousarray(arr).tobytes(),target); a={'bufferView':bv,'componentType':ctype,'count':int(arr.shape[0]),'type':typ}
    if minmax: a['min']=arr.min(0).tolist(); a['max']=arr.max(0).tolist()
    TJ['accessors'].append(a); return len(TJ['accessors'])-1
texmap={}
def copy_tex(ti):
    if ti in texmap: return texmap[ti]
    img=DJ['images'][DJ['textures'][ti]['source']]; bv=DJ['bufferViews'][img['bufferView']]
    data=DB[bv.get('byteOffset',0):bv.get('byteOffset',0)+bv['byteLength']]
    TJ.setdefault('images',[]).append({'bufferView':add_view(data),'mimeType':img.get('mimeType','image/png')})
    TJ.setdefault('textures',[]).append({'source':len(TJ['images'])-1}); texmap[ti]=len(TJ['textures'])-1; return texmap[ti]
for p in dmesh['primitives']:
    mat=DJ['materials'][p['material']]
    if mat['name'] not in garments: continue
    idx=acc(DJ,DB,p['indices']).astype(np.int64); used=np.unique(idx); remap=np.full(idx.max()+1,-1); remap[used]=np.arange(len(used))
    A=p['attributes']; P=acc(DJ,DB,A['POSITION'])[used].astype(np.float64); N=acc(DJ,DB,A['NORMAL'])[used].astype(np.float64)
    UV=acc(DJ,DB,A['TEXCOORD_0'])[used].astype(np.float32); Jt=acc(DJ,DB,A['JOINTS_0'])[used].astype(np.int64); W=acc(DJ,DB,A['WEIGHTS_0'])[used].astype(np.float64)
    W/=np.maximum(W.sum(1,keepdims=True),1e-9)
    Ph=np.c_[P,np.ones(len(P))]; outP=np.zeros((len(P),3)); outN=np.zeros((len(P),3))
    for k in range(4):
        tj=np.array(dmap)[Jt[:,k]]; M=TW[tj]@DI[Jt[:,k]]          # donor mesh space -> target mesh space through this bone
        outP+=W[:,k:k+1]*np.einsum('nij,nj->ni',M,Ph)[:,:3]; outN+=W[:,k:k+1]*np.einsum('nij,nj->ni',M[:,:3,:3],N)
    outN/=np.maximum(np.linalg.norm(outN,axis=1,keepdims=True),1e-9); outP+=outN*INFL
    newJ=np.array(dmap)[Jt].astype(np.uint16)
    # fit to the target body: push garment points that sink into the skin back out, and take the skin's own weights
    from scipy.spatial import cKDTree
    if not hasattr(sys,'_body'):
        bp,bn,bj,bw=[],[],[],[]
        for q in tmesh['primitives']:
            if TJ['materials'][q['material']]['name'] not in BODY: continue
            qa=q['attributes']; qi=np.unique(acc(TJ,TB,q['indices']))
            bp.append(acc(TJ,TB,qa['POSITION'])[qi]); bn.append(acc(TJ,TB,qa['NORMAL'])[qi]); bj.append(acc(TJ,TB,qa['JOINTS_0'])[qi]); bw.append(acc(TJ,TB,qa['WEIGHTS_0'])[qi])
        sys._body=[np.concatenate(x).astype(np.float64) for x in (bp,bn,bj,bw)]; sys._tree=cKDTree(sys._body[0])
    bp,bn,bj,bw=sys._body
    for it in range(3):
        dist,ii=sys._tree.query(outP)
        d=np.einsum('ij,ij->i',outP-bp[ii],bn[ii])
        push=np.clip(MARGIN-d,0,None)*(dist<0.12)
        outP+=bn[ii]*push[:,None]
    dist,ii=sys._tree.query(outP,k=4); wk=1/np.maximum(dist,1e-4); wk/=wk.sum(1,keepdims=True)
    acc_w={}
    newJ=np.zeros((len(outP),4),np.uint16); newW=np.zeros((len(outP),4))
    for v in range(len(outP)):
        tot={}
        for kk in range(4):
            for c in range(4):
                jn=int(bj[ii[v,kk],c]); tot[jn]=tot.get(jn,0)+wk[v,kk]*bw[ii[v,kk],c]
        top=sorted(tot.items(),key=lambda x:-x[1])[:4]; sw=sum(x[1] for x in top)
        for c,(jn,ww) in enumerate(top): newJ[v,c]=jn; newW[v,c]=ww/sw
    W=newW
    prim={'attributes':{'POSITION':add_acc(outP.astype(np.float32),5126,'VEC3',34962,True),'NORMAL':add_acc(outN.astype(np.float32),5126,'VEC3',34962),
          'TEXCOORD_0':add_acc(UV,5126,'VEC2',34962),'JOINTS_0':add_acc(newJ,5123,'VEC4',34962),'WEIGHTS_0':add_acc(W.astype(np.float32),5126,'VEC4',34962)},
          'indices':add_acc(remap[idx].astype(np.uint32),5125,'SCALAR',34963)}
    nm=json.loads(json.dumps(mat)); pbr=nm.get('pbrMetallicRoughness',{})
    if 'baseColorTexture' in pbr: pbr['baseColorTexture']={'index':copy_tex(pbr['baseColorTexture']['index'])}
    if 'normalTexture' in nm: nm['normalTexture']={'index':copy_tex(nm['normalTexture']['index'])}
    pbr.pop('metallicRoughnessTexture',None); nm.pop('occlusionTexture',None); nm.pop('emissiveTexture',None)
    TJ['materials'].append(nm); prim['material']=len(TJ['materials'])-1; tmesh['primitives'].append(prim)
    print('added',mat['name'],len(used),'verts')
tmesh['primitives']=[p for p in tmesh['primitives'] if TJ['materials'][p['material']]['name'] not in hide]
while len(TB)%4: TB.append(0)
TJ['buffers'][0]['byteLength']=len(TB)
js=json.dumps(TJ,separators=(',',':')).encode()
while len(js)%4: js+=b' '
open(dst,'wb').write(struct.pack('<III',0x46546C67,2,28+len(js)+len(TB))+struct.pack('<II',len(js),0x4E4F534A)+js+struct.pack('<II',len(TB),0x004E4942)+TB)
