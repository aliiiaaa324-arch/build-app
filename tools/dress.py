# dress a skinned target model in garments taken from another skinned model (same main bone names after the Ara bake)
#   outer garments: carried bone by bone to the target's bind pose, pushed out of the skin, skin weights from the body
#   inner garments: same, then pulled inside the outer ones (a T-shirt under an open jacket and tucked into trousers)
#   rigid garments: follow one main bone as a solid (shoes on the feet)
import json,struct,sys,numpy as np
from scipy.spatial import cKDTree
tgt,don,dst,spec,hide=sys.argv[1:6]; hide=set(hide.split(',')) if hide else set()
items=[x.split(':') for x in spec.split(',')]          # name:mode:margin   mode = outer|inner|rigid
def load(f):
    d=open(f,'rb').read(); L=struct.unpack('<I',d[12:16])[0]; J=json.loads(d[20:20+L]); bl=struct.unpack('<I',d[20+L:24+L])[0]
    return J,bytearray(d[28+L:28+L+bl])
TJ,TB=load(tgt); DJ,DB=load(don)
CT={5121:np.uint8,5123:np.uint16,5125:np.uint32,5126:np.float32}; NC={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}
def acc(J,B,i):
    a=J['accessors'][i]; bv=J['bufferViews'][a['bufferView']]; n=NC[a['type']]; t=CT[a['componentType']]
    st=bv.get('byteStride'); off=bv.get('byteOffset',0)+a.get('byteOffset',0); isz=np.dtype(t).itemsize*n
    if st and st!=isz: arr=np.frombuffer(bytes(B),np.uint8,a['count']*st,off).reshape(a['count'],st)[:,:isz].copy().view(t).reshape(a['count'],n)
    else: arr=np.frombuffer(bytes(B),t,a['count']*n,off).reshape(a['count'],n).copy()
    if a.get('normalized') and t!=np.float32: arr=arr.astype(np.float32)/np.iinfo(t).max
    return arr if n>1 else arr[:,0]
def ibms(J,B): return acc(J,B,J['skins'][0]['inverseBindMatrices']).reshape(-1,4,4).transpose(0,2,1)
tn=[TJ['nodes'][k]['name'] for k in TJ['skins'][0]['joints']]
TW=np.linalg.inv(ibms(TJ,TB)); DI=ibms(DJ,DB)
CORE={'Hips','Spine','Spine1','Spine2','Neck','Head'}|{s+b for s in ('Left','Right') for b in ('Shoulder','Arm','ForeArm','Hand','UpLeg','Leg','Foot')}
par={c:i for i,n in enumerate(DJ['nodes']) for c in n.get('children',[])}
dmap=[]
for node in DJ['skins'][0]['joints']:
    nd=node
    while not (DJ['nodes'][nd]['name'] in CORE and DJ['nodes'][nd]['name'] in tn) and nd in par: nd=par[nd]
    nm=DJ['nodes'][nd]['name']; dmap.append(tn.index(nm if nm in tn else 'Hips'))
dmap=np.array(dmap)
tmesh=TJ['meshes'][0]
FOOT_H=0.13
SINK=0.012
NECK_Y=1.50
ZBACK=-0.05
DHOOD_Y=float(__import__('os').environ.get('DHOOD_Y','1.3'))
HOOD_Y=float(__import__('os').environ.get('HOOD_Y','9'))
BODY={'Std_Skin_Body','Std_Skin_Arm','Std_Skin_Leg','Boxers'}
bp,bn,bj,bw=[],[],[],[]
for q in tmesh['primitives']:
    if TJ['materials'][q['material']]['name'] not in BODY: continue
    qa=q['attributes']; qi=np.unique(acc(TJ,TB,q['indices']))
    bp.append(acc(TJ,TB,qa['POSITION'])[qi]); bn.append(acc(TJ,TB,qa['NORMAL'])[qi]); bj.append(acc(TJ,TB,qa['JOINTS_0'])[qi]); bw.append(acc(TJ,TB,qa['WEIGHTS_0'])[qi])
bp,bn,bj,bw=[np.concatenate(x).astype(np.float64) for x in (bp,bn,bj,bw)]; btree=cKDTree(bp)
def push_out(P,N,cp,cn,tree,margin,its=4):
    for _ in range(its):
        dist,ii=tree.query(P); d=np.einsum('ij,ij->i',P-cp[ii],cn[ii])
        P=P+cn[ii]*(np.clip(margin-d,0,None)*(dist<0.1))[:,None]
    return P
def pull_in(P,cp,cn,tree,margin):
    dist,ii=tree.query(P); d=np.einsum('ij,ij->i',P-cp[ii],cn[ii])
    return P-cn[ii]*(np.clip(d+margin,0,None)*(dist<0.05))[:,None]
def skin_weights(P):
    dist,ii=btree.query(P,k=4); wk=1/np.maximum(dist,1e-4); wk/=wk.sum(1,keepdims=True)
    J=np.zeros((len(P),4),np.uint16); W=np.zeros((len(P),4))
    for v in range(len(P)):
        tot={}
        for kk in range(4):
            for c in range(4):
                j=int(bj[ii[v,kk],c]); tot[j]=tot.get(j,0)+wk[v,kk]*bw[ii[v,kk],c]
        top=sorted(tot.items(),key=lambda x:-x[1])[:4]; s=sum(x[1] for x in top)
        for c,(j,w) in enumerate(top): J[v,c]=j; W[v,c]=w/s
    return J,W
def smooth(P,idx,mask,k=0.5,its=2):
    tri=idx.reshape(-1,3); n=len(P)
    for _ in range(its):
        acc_=np.zeros_like(P); cnt=np.zeros(n)
        for a,b in ((0,1),(1,2),(2,0)):
            np.add.at(acc_,tri[:,a],P[tri[:,b]]); np.add.at(cnt,tri[:,a],1)
        avg=acc_/np.maximum(cnt,1)[:,None]; P=np.where(mask[:,None],P+(avg-P)*k,P)
    return P
def add_view(data,target=None):
    while len(TB)%4: TB.append(0)
    off=len(TB); TB.extend(data); v={'buffer':0,'byteOffset':off,'byteLength':len(data)}
    if target: v['target']=target
    TJ['bufferViews'].append(v); return len(TJ['bufferViews'])-1
def add_acc(arr,ct,typ,target=None,mm=False):
    a={'bufferView':add_view(np.ascontiguousarray(arr).tobytes(),target),'componentType':ct,'count':int(arr.shape[0]),'type':typ}
    if mm: a['min']=arr.min(0).tolist(); a['max']=arr.max(0).tolist()
    TJ['accessors'].append(a); return len(TJ['accessors'])-1
texmap={}
def copy_tex(ti):
    if ti in texmap: return texmap[ti]
    img=DJ['images'][DJ['textures'][ti]['source']]; bv=DJ['bufferViews'][img['bufferView']]
    TJ.setdefault('images',[]).append({'bufferView':add_view(DB[bv.get('byteOffset',0):bv.get('byteOffset',0)+bv['byteLength']]),'mimeType':img.get('mimeType','image/png')})
    TJ.setdefault('textures',[]).append({'source':len(TJ['images'])-1}); texmap[ti]=len(TJ['textures'])-1; return texmap[ti]
prims={DJ['materials'][p['material']]['name']:p for p in DJ['meshes'][0]['primitives']}
done={}
for name,mode,margin in items:
    margin=float(margin); p=prims[name]; mat=DJ['materials'][p['material']]
    idx=acc(DJ,DB,p['indices']).astype(np.int64); used=np.unique(idx); remap=np.full(idx.max()+1,-1); remap[used]=np.arange(len(used)); lidx=remap[idx]
    A=p['attributes']; P=acc(DJ,DB,A['POSITION'])[used].astype(np.float64)
    P0=P.copy(); N=acc(DJ,DB,A['NORMAL'])[used].astype(np.float64)
    UV=acc(DJ,DB,A['TEXCOORD_0'])[used].astype(np.float32); Jt=acc(DJ,DB,A['JOINTS_0'])[used].astype(np.int64); W=acc(DJ,DB,A['WEIGHTS_0'])[used].astype(np.float64)
    W/=np.maximum(W.sum(1,keepdims=True),1e-9)
    if mode=='shoe':
        J=np.zeros((len(P),4),np.uint16); W=np.zeros((len(P),4)); W[:,0]=1
        tgtfoot=bp[:,1]<FOOT_H
        for side in (1,-1):
            ms=np.sign(P[:,0])==side; mt=tgtfoot&(np.sign(bp[:,0])==side)
            lo,hi=P[ms].min(0),P[ms].max(0); tlo,thi=bp[mt].min(0),bp[mt].max(0)
            room=np.array([0.012,0.0,0.015]); tlo=tlo-room*np.array([1,0,1]); thi=thi+room
            tlo[1]=min(tlo[1],0.0)
            sc=(thi-tlo)/np.maximum(hi-lo,1e-6)
            P[ms]=tlo+(P[ms]-lo)*sc; N[ms]=N[ms]/sc; 
            # the foot bone of this side: the one most of the foot's skin follows
            fj=np.bincount(bj[mt][:,0].astype(np.int64),weights=bw[mt][:,0]).argmax(); J[ms,0]=fj
        print('shoe fit done')
    elif mode=='rigid':   # every vertex follows the main bone that carries most of it
        tj=dmap[Jt]; best=np.zeros(len(P),np.int64)
        for v in range(len(P)):
            tot={}
            for c in range(4): tot[tj[v,c]]=tot.get(tj[v,c],0)+W[v,c]
            best[v]=max(tot,key=tot.get)
        src=np.zeros(len(P),np.int64)
        for v in range(len(P)): src[v]=Jt[v][np.argmax([W[v,c] if tj[v,c]==best[v] else -1 for c in range(4)])]
        M=TW[best]@DI[src]; Ph=np.c_[P,np.ones(len(P))]
        P=np.einsum('nij,nj->ni',M,Ph)[:,:3]; N=np.einsum('nij,nj->ni',M[:,:3,:3],N)
        J=np.zeros((len(P),4),np.uint16); J[:,0]=best; W=np.zeros((len(P),4)); W[:,0]=1
    else:
        Ph=np.c_[P,np.ones(len(P))]; oP=np.zeros((len(P),3)); oN=np.zeros((len(P),3))
        for k in range(4):
            M=TW[dmap[Jt[:,k]]]@DI[Jt[:,k]]
            oP+=W[:,k:k+1]*np.einsum('nij,nj->ni',M,Ph)[:,:3]; oN+=W[:,k:k+1]*np.einsum('nij,nj->ni',M[:,:3,:3],N)
        P,N=oP,oN
        moved=P.copy()
        P=push_out(P,N,bp,bn,btree,margin)
        if mode=='inner':
            for o,(op,on) in done.items():
                if o in ('jacket','Shirt'): t=cKDTree(op); P=pull_in(P,op,on,t,0.006)
            P=push_out(P,N,bp,bn,btree,margin*0.6)      # the skin still wins over the jacket's pull
        J,W=skin_weights(P)
    N/=np.maximum(np.linalg.norm(N,axis=1,keepdims=True),1e-9)
    if name=='jacket' and HOOD_Y<9:
        t3=lidx.reshape(-1,3); off_body=btree.query(P)[0]
        donor_hood=(P0[t3][:,:,1].mean(1)>DHOOD_Y)&(P0[t3][:,:,2].mean(1)<-0.05)
        hood=((P[t3][:,:,1]>HOOD_Y).all(1)&(P[t3][:,:,2].mean(1)<ZBACK)) | ((P[t3][:,:,1].min(1)>1.30)&(P[t3][:,:,2].mean(1)<ZBACK)&(off_body[t3].min(1)>0.038)) | donor_hood
        sel=(P[t3][:,:,1].min(1)>1.30)&(P[t3][:,:,2].mean(1)<ZBACK)
        for t in (0.026,0.03,0.035,0.04,0.05,0.06): print('  off',t,int((sel&(off_body[t3].min(1)>t)).sum()),'of',int(sel.sum()))
        lidx=t3[~hood].reshape(-1); print('hood triangles dropped',int(hood.sum()))
    done[name]=(P,N)
    prim={'attributes':{'POSITION':add_acc(P.astype(np.float32),5126,'VEC3',34962,True),'NORMAL':add_acc(N.astype(np.float32),5126,'VEC3',34962),
          'TEXCOORD_0':add_acc(UV,5126,'VEC2',34962),'JOINTS_0':add_acc(J.astype(np.uint16),5123,'VEC4',34962),'WEIGHTS_0':add_acc(W.astype(np.float32),5126,'VEC4',34962)},
          'indices':add_acc(lidx.astype(np.uint32),5125,'SCALAR',34963)}
    nm=json.loads(json.dumps(mat)); pbr=nm.get('pbrMetallicRoughness',{})
    if 'baseColorTexture' in pbr: pbr['baseColorTexture']={'index':copy_tex(pbr['baseColorTexture']['index'])}
    if 'normalTexture' in nm: nm['normalTexture']={'index':copy_tex(nm['normalTexture']['index'])}
    for k in ('occlusionTexture','emissiveTexture'): nm.pop(k,None)
    pbr.pop('metallicRoughnessTexture',None)
    TJ['materials'].append(nm); prim['material']=len(TJ['materials'])-1; tmesh['primitives'].append(prim)
    print(name,mode,len(P))
# skin under the clothes sinks a little, so it never shows through between garment vertices (it is not seen there)
GP=np.concatenate([v[0] for k,v in done.items() if k!='shoes']); GN=np.concatenate([v[1] for k,v in done.items() if k!='shoes']); gt=cKDTree(GP)
posacc=None; vset=set()
for p in tmesh['primitives']:
    if TJ['materials'][p['material']]['name'] in ('Std_Skin_Body','Std_Skin_Arm'):
        posacc=p['attributes']['POSITION']; vset|=set(np.unique(acc(TJ,TB,p['indices'])).tolist())
if posacc is not None:
    PA=acc(TJ,TB,posacc).astype(np.float64); NA=acc(TJ,TB,[p for p in tmesh['primitives'] if p['attributes']['POSITION']==posacc][0]['attributes']['NORMAL']).astype(np.float64)
    vi=np.array(sorted(vset)); dist,ii=gt.query(PA[vi])
    covered=(dist<0.045)&(np.einsum('ij,ij->i',GP[ii]-PA[vi],NA[vi])>0)&(PA[vi][:,1]<NECK_Y)   # a garment just outside, below the collar
    PA[vi[covered]]-=NA[vi[covered]]*SINK
    a=TJ['accessors'][posacc]; bv=TJ['bufferViews'][a['bufferView']]; off=bv.get('byteOffset',0)+a.get('byteOffset',0); st=bv.get('byteStride') or 12
    for k in vi[covered]: TB[off+k*st:off+k*st+12]=PA[k].astype(np.float32).tobytes()
    print('sunk skin verts',int(covered.sum()))
tmesh['primitives']=[p for p in tmesh['primitives'] if TJ['materials'][p['material']]['name'] not in hide]
# toenails go with the hidden feet: keep only the nail triangles above the ankle (the fingernails)
for p in tmesh['primitives']:
    if TJ['materials'][p['material']]['name']!='Std_Nails': continue
    ix=acc(TJ,TB,p['indices']).astype(np.int64).reshape(-1,3); PP=acc(TJ,TB,p['attributes']['POSITION'])
    keep=ix[(PP[ix][:,:,1]>FOOT_H).all(1)].reshape(-1)
    p['indices']=add_acc(keep.astype(np.uint32),5125,'SCALAR',34963)
while len(TB)%4: TB.append(0)
TJ['buffers'][0]['byteLength']=len(TB)
js=json.dumps(TJ,separators=(',',':')).encode()
while len(js)%4: js+=b' '
open(dst,'wb').write(struct.pack('<III',0x46546C67,2,28+len(js)+len(TB))+struct.pack('<II',len(js),0x4E4F534A)+js+struct.pack('<II',len(TB),0x004E4942)+TB)
