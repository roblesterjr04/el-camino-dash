#!/usr/bin/env python3
"""Single-net maze router on a 0.1 mm grid, two layers: finishes what Freerouting leaves on the two-layer board (2026-12-09).
Usage (KiCad python, run from AICard/generate):
   maze.py NET REF-PAD [--to REF-PAD | --to-main]   (--to-main: to the net's main pour)
Plain GND stitching vias (no track on them) do not block a non-GND route; the ones it passes too close to are deleted.
MZ_IGNORE=net,net: those nets' tracks are not obstacles (lift them: delete what the new route crosses and re-route them)."""
import sys, heapq, math, numpy as np, pcbnew
args=sys.argv[1:]; sys.argv=[sys.argv[0]]; sys.path.insert(0,'.')
import gen_pcb as G
NET=args[0]; SRC=args[1]; TO=args[3] if len(args)>3 and args[2]=='--to' else None
import os
S=float(os.environ.get("MZ_S","0.1")); HW=float(os.environ.get("MZ_HW","0.125")); CLR=float(os.environ.get("MZ_CLR","0.2")); VR=0.3
b=pcbnew.LoadBoard(G.PCB); G.rules(b)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
NX,NY=int(G.W/S)+1,int(G.H/S)+1
xs=G.OX+np.arange(NX)*S; ys=G.OY+np.arange(NY)*S
LAY=[pcbnew.F_Cu,pcbnew.B_Cu]
blk=np.zeros((2,NY,NX),bool)       # track centre may not go here
vblk=np.zeros((NY,NX),bool)        # via centre may not go here
def mark_circle(arr,cx,cy,r):
    i0,i1=max(0,int((cx-r-G.OX)/S)-1),min(NX,int((cx+r-G.OX)/S)+2); j0,j1=max(0,int((cy-r-G.OY)/S)-1),min(NY,int((cy+r-G.OY)/S)+2)
    X,Y=np.meshgrid(xs[i0:i1],ys[j0:j1]); arr[j0:j1,i0:i1]|=(X-cx)**2+(Y-cy)**2<r*r
def mark_seg(arr,ax,ay,ex,ey,r):
    i0,i1=max(0,int((min(ax,ex)-r-G.OX)/S)-1),min(NX,int((max(ax,ex)+r-G.OX)/S)+2); j0,j1=max(0,int((min(ay,ey)-r-G.OY)/S)-1),min(NY,int((max(ay,ey)+r-G.OY)/S)+2)
    X,Y=np.meshgrid(xs[i0:i1],ys[j0:j1]); dx,dy=ex-ax,ey-ay; L=dx*dx+dy*dy
    u=np.clip(((X-ax)*dx+(Y-ay)*dy)/L,0,1) if L else 0
    arr[j0:j1,i0:i1]|=(X-ax-u*dx)**2+(Y-ay-u*dy)**2<r*r
def mark_rect(arr,x1,y1,x2,y2,r):
    i0,i1=max(0,int((x1-r-G.OX)/S)),min(NX,int((x2+r-G.OX)/S)+2); j0,j1=max(0,int((y1-r-G.OY)/S)),min(NY,int((y2+r-G.OY)/S)+2)
    X,Y=np.meshgrid(xs[i0:i1],ys[j0:j1])
    dx=np.maximum(np.maximum(x1-X,X-x2),0); dy=np.maximum(np.maximum(y1-Y,Y-y2),0)
    arr[j0:j1,i0:i1]|=dx*dx+dy*dy<r*r
removable=[]
tracked=set()
for t in b.GetTracks():
    if t.GetClass()!='PCB_VIA': tracked|={(t.GetStart().x,t.GetStart().y),(t.GetEnd().x,t.GetEnd().y)}
IGNORE=set(filter(None,os.environ.get('MZ_IGNORE','').split(',')))   # nets whose tracks are lifted: re-route them after
for t in b.GetTracks():
    n=t.GetNetname()
    if n==NET or n in IGNORE: continue
    if t.GetClass()=='PCB_VIA':
        p=t.GetPosition(); x,y=p.x/1e6,p.y/1e6; r=G.via_width(t)/2e6
        if NET!='GND' and n=='GND' and (p.x,p.y) not in tracked:
            removable.append(t); continue
        for k in range(2): mark_circle(blk[k],x,y,r+CLR+HW)
        mark_circle(vblk,x,y,r+CLR+VR)
    else:
        a,e=t.GetStart(),t.GetEnd(); k=LAY.index(t.GetLayer()); w=t.GetWidth()/2e6
        mark_seg(blk[k],a.x/1e6,a.y/1e6,e.x/1e6,e.y/1e6,w+CLR+HW); mark_seg(vblk,a.x/1e6,a.y/1e6,e.x/1e6,e.y/1e6,w+CLR+VR)
pads={}
for f in b.GetFootprints():
    for p in f.Pads():
        pads[f.GetReference()+'-'+p.GetNumber()]=p
        bb=p.GetBoundingBox(); r=(bb.GetLeft()/1e6,bb.GetTop()/1e6,bb.GetRight()/1e6,bb.GetBottom()/1e6)
        if p.GetNetname()==NET: continue
        for k,L in enumerate(LAY):
            if p.IsOnLayer(L) or p.GetDrillSize().x>0: mark_rect(blk[k],*r,CLR+HW)
        mark_rect(vblk,*r,CLR+VR)
        if p.GetDrillSize().x>0:
            mark_circle(vblk,p.GetPosition().x/1e6,p.GetPosition().y/1e6,p.GetDrillSize().x/2e6+0.3+VR)
for f in b.GetFootprints():          # no vias under parts' bodies (courtyards) except where the part is the route's own
    f.BuildCourtyardCaches()
    if f.GetReference() in os.environ.get('MZ_VIA_UNDER','').split(','): continue
    c=f.GetCourtyard(pcbnew.F_CrtYd)
    for k in range(c.OutlineCount()):
        q=c.Outline(k).BBox(); mark_rect(vblk,q.GetLeft()/1e6,q.GetTop()/1e6,q.GetRight()/1e6,q.GetBottom()/1e6,0)
    for z in f.Zones():
        q=z.GetBoundingBox()
        for arr in (blk[0],blk[1],vblk): mark_rect(arr,q.GetLeft()/1e6,q.GetTop()/1e6,q.GetRight()/1e6,q.GetBottom()/1e6,HW)
edge=0.6
for hx,hy in G.HOLES:                 # the module's standoffs (M2.5, about 5 mm across)
    for arr in (blk[0],blk[1],vblk): mark_circle(arr,G.OX+hx,G.OY+hy,2.9+HW)
for arr in (blk[0],blk[1],vblk):
    arr[:,:int(edge/S)+1]=True; arr[:,-int(edge/S)-1:]=True; arr[:int(edge/S)+1,:]=True; arr[-int(edge/S)-1:,:]=True
x1,y1,x2,y2=G.MODULE_B_KEEPOUT; mark_rect(blk[1],G.OX+x1,G.OY+y1,G.OX+x2,G.OY+y2,HW)
if NET!='/AUX_GND' and not os.environ.get('MZ_AUX'):
    x1,y1,x2,y2=G.AUX_REGION
    for arr in (blk[0],blk[1],vblk): mark_rect(arr,G.OX+x1,G.OY+y1,G.OX+x2,G.OY+y2,0.4)
def cell(x,y): return int(round((y-G.OY)/S)),int(round((x-G.OX)/S))
def pad_cells(p):
    bb=p.GetBoundingBox(); out=[]
    for k,L in enumerate(LAY):
        if not p.IsOnLayer(L): continue
        for x in np.arange(bb.GetLeft()/1e6+0.05,bb.GetRight()/1e6,S):
            for y in np.arange(bb.GetTop()/1e6+0.05,bb.GetBottom()/1e6,S):
                if p.HitTest(pcbnew.VECTOR2I(G.mm(float(x)),G.mm(float(y)))): out.append((k,)+cell(x,y))
    return out
src=pad_cells(pads[SRC])
# targets: a pad, or the net's main pour (deep inside it)
tgt=set()
if TO: tgt=set(pad_cells(pads[TO]))
else:
    psets=[]
    for z in b.Zones():
        if z.GetIsRuleArea() or z.GetNetname()!=NET: continue
        for k,L in enumerate(LAY):
            if z.IsOnLayer(L): psets.append((k,z.GetFilledPolysList(L)))
    # the main piece on each layer: the outline (with its holes) of largest area
    mains=[]
    for k,ps in psets:
        i=max(range(ps.OutlineCount()),key=lambda i:ps.Outline(i).Area())
        one=pcbnew.SHAPE_POLY_SET(); one.AddOutline(ps.Outline(i))
        for h in range(ps.HoleCount(i)): one.AddHole(ps.Hole(i,h))
        mains.append((k,one))
    sx,sy=pads[SRC].GetPosition().x/1e6,pads[SRC].GetPosition().y/1e6
    r=HW+0.15
    ring=[(r*math.cos(a_),r*math.sin(a_)) for a_ in np.arange(0,2*math.pi,math.pi/4)]+[(0,0)]
    for k,one in mains:
        for x in np.arange(sx-12,sx+12,S):
            for y in np.arange(sy-12,sy+12,S):
                if all(one.Contains(pcbnew.VECTOR2I(G.mm(float(x+dx)),G.mm(float(y+dy)))) for dx,dy in ring): tgt.add((k,)+cell(x,y))

for s in src:                          # the source pad itself is free
    blk[s[0],s[1],s[2]]=False
for s in tgt: blk[s[0],s[1],s[2]]=False
VIA_COST=25
D=[(1,0,1),(-1,0,1),(0,1,1),(0,-1,1),(1,1,1.414),(1,-1,1.414),(-1,1,1.414),(-1,-1,1.414)]
tj=np.array([t[1] for t in tgt]); ti=np.array([t[2] for t in tgt])
cj,ci=int(tj.mean()),int(ti.mean())
h=lambda j,i: 0.0 if TO is None else math.hypot(j-cj,i-ci)*0.9
dist={}; prev={}; pq=[]
for s in src: dist[s]=0; heapq.heappush(pq,(h(s[1],s[2]),0,s))
end=None
while pq:
    f,g,n=heapq.heappop(pq)
    if dist.get(n,1e18)<g: continue
    if n in tgt: end=n; break
    k,j,i=n
    for dj,di,c in D:
        m=(k,j+dj,i+di)
        if 0<=m[1]<NY and 0<=m[2]<NX and not blk[m]:
            ng=g+c
            if ng<dist.get(m,1e18): dist[m]=ng; prev[m]=n; heapq.heappush(pq,(ng+h(m[1],m[2]),ng,m))
    if not vblk[j,i]:
        m=(1-k,j,i)
        if not blk[m]:
            ng=g+VIA_COST
            if ng<dist.get(m,1e18): dist[m]=ng; prev[m]=n; heapq.heappush(pq,(ng+h(j,i),ng,m))
if not end:
    reach=set(n for n in dist)
    print(NET,SRC,'-> no route; reached %d cells, bbox x %.1f-%.1f y %.1f-%.1f' % (len(reach), min(n[2] for n in reach)*S, max(n[2] for n in reach)*S, min(n[1] for n in reach)*S, max(n[1] for n in reach)*S)); sys.exit(1)
path=[end]
while path[-1] in prev: path.append(prev[path[-1]])
path.reverse()
P=lambda n:(G.OX+n[2]*S,G.OY+n[1]*S)
netobj=b.FindNet(NET); segs=[]; vias=[]
run=[path[0]]
def flush(run):
    pts=[run[0]]
    for a,bb_,c in zip(run,run[1:],run[2:]):
        if (bb_[1]-a[1],bb_[2]-a[2])!=(c[1]-bb_[1],c[2]-bb_[2]): pts.append(bb_)
    pts.append(run[-1])
    for a,e in zip(pts,pts[1:]):
        if a!=e: segs.append((a[0],P(a),P(e)))
for a,e in zip(path,path[1:]):
    if a[0]!=e[0]:
        flush(run); vias.append(P(a)); run=[e]
    else: run.append(e)
flush(run)
for k,a,e in segs:
    t=pcbnew.PCB_TRACK(b); t.SetStart(pcbnew.VECTOR2I(G.mm(a[0]),G.mm(a[1]))); t.SetEnd(pcbnew.VECTOR2I(G.mm(e[0]),G.mm(e[1])))
    t.SetWidth(G.mm(2*HW if NET in ('GND','/AUX_GND') else 0.2)); t.SetLayer(LAY[k]); t.SetNet(netobj); b.Add(t)
for x,y in vias:
    v=pcbnew.PCB_VIA(b); v.SetPosition(pcbnew.VECTOR2I(G.mm(x),G.mm(y))); v.SetWidth(G.mm(0.6)); v.SetDrill(G.mm(0.3)); v.SetNet(netobj); b.Add(v)
gone=0
for t in removable:
    p=t.GetPosition(); x,y=p.x/1e6,p.y/1e6
    near=any(math.hypot(x-vx,y-vy)<0.6+CLR+0.05 for vx,vy in vias)
    for k,a,e in segs:
        dx,dy=e[0]-a[0],e[1]-a[1]; L=dx*dx+dy*dy; u=0 if L==0 else max(0,min(1,((x-a[0])*dx+(y-a[1])*dy)/L))
        if math.hypot(x-a[0]-u*dx,y-a[1]-u*dy)<0.3+CLR+HW+0.05: near=True
    if near: b.Delete(t); gone+=1
pcbnew.ZONE_FILLER(b).Fill(b.Zones()); pcbnew.SaveBoard(G.PCB,b)
L=sum(math.hypot(e[0]-a[0],e[1]-a[1]) for k,a,e in segs)
print(NET,SRC,'->',TO or 'main pour','%.1f mm, %d segments, %d vias, %d stitching vias removed' % (L,len(segs),len(vias),gone))
