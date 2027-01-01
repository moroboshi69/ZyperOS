#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Build the site's R36Max (and the renders reviewed with it) in Blender. Run
by hand:
  blender -b --python tools/build-r36max-model.py -- --render

A model of ours for the website's 3D viewer, not a CAD conversion and not a
manufacturing model. Its measures are src/device/r36max_measures.h's, read
from there, so the tutorial's drawing and this model are one handheld. What
that file doesn't have was read off pictures of the same shell, straight from
all six sides, scaled by its 83 mm: the back, the sides and the bottom edge
rest on one set of them. The pictures themselves are not in the repository.
No maker's mark is modelled, and the place of its label is blank.

Every number below marked GUESS was not measured: picked to look right. No
R36Max has been measured with calipers yet. A measured number replaces the one
here and in r36max_measures.h.

Its colour is the clear black one, the only one seen from every side: black
keys, a white football for FN, A B X Y's letters in four colours. A dark board,
a battery and the ports' steel shells, plain blocks, are what shows through the
plastic; its real boards and screw posts are not modelled.

Blender coordinates, as design/tools/build-pixel2-model.py's: x right, -y front,
z up, millimetres, the body's middle at the origin. glTF export converts to
y-up. The editable .blend and review renders go in build/r36max-model/; the
deployment asset goes in design/handhelds/models/r36max.glb. --render also
draws the poster and its thumbnail in the Pixel 2 poster's pose and scale
(8.807 px a millimetre), with a square 720x720 home on its screen
(res/readme/r36max/systems.png, or the R36S Plus's, the same size, until it
has its own), or R36MAX_SCREEN, and the music section's picture, its Now
Playing on the screen.
"""
import functools
import math
import re
import sys
import os
from pathlib import Path
import bpy
import numpy as np
from mathutils import Vector, Matrix
from mathutils.geometry import delaunay_2d_cdt

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/r36max-model'
OUT.mkdir(parents=True, exist_ok=True)
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 0.001
# Nothing of the computer that draws them in the pictures' data (the .blend's path, the times)
for stamp in dir(scene.render):
    if stamp.startswith('use_stamp_'):
        setattr(scene.render, stamp, False)
objects = []
# The studio light's strength; the area lights below draw the clean highlights
STUDIO = float(os.environ.get('STUDIO', '1.0'))

def linear(c):
    return c / 12.92 if c < .04045 else ((c + .055) / 1.055) ** 2.4

def material(name, color, metal=0, rough=.4):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes.get('Principled BSDF')
    rgb = tuple(linear(int(color[i:i+2],16)/255) for i in (0,2,4))
    p.inputs['Base Color'].default_value = (*rgb,1)
    p.inputs['Metallic'].default_value = metal
    p.inputs['Roughness'].default_value = rough
    m.diffuse_color = (*rgb,1)
    return m


def coated(m, weight=.6, rough=.12):
    p=m.node_tree.nodes.get('Principled BSDF')
    p.inputs['Coat Weight'].default_value=weight
    p.inputs['Coat Roughness'].default_value=rough
    return m
# The clear black unit: black keys, sticks and shoulders, the football white on
# black, the letters in four colours.
SHELL = os.environ.get('R36MAX_SHELL', '2b2b2d')
def shade(c, k): return ''.join('%02x' % min(255, round(int(c[i:i+2],16)*k)) for i in (0,2,4))
shell = coated(material('Black plastic shell', SHELL, 0, .4), .25)
seam = material('Seams', shade(SHELL,.3), 0, .6)
moulded = material('Moulded words', shade(SHELL,.35), 0, .5)
bowls = material('Stick bowls', shade(SHELL,.45), 0, .5)
plastic = coated(material('Black plastic keys', '17181a', 0, .42), .35, .2)
rubber = material('Stick caps', '151618', 0, .55)
sunk = material('Marks in the keys', '050506', 0, .6)
black = material('Port and socket interiors', '0b0c10', 0, .75)
tongue = material('Port tongues', '15161a', 0, .5)
silver = material('Steel port rims', 'b9bfc0', .9, .24)
screw = material('Screws', 'b4b2ac', .8, .35)
glass = material('Black glass', '07080b', .05, .12)
ballblack = coated(material('Football black', '0c0d0f', 0, .3), .6, .1)
ballwhite = coated(material('Football white', 'dcdcd8', 0, .35), .4, .12)
# Deeper than the pictures' own values: the studio's front light lifts them to it
LETTER = {'X': material('X blue', '1d55c4', 0, .7), 'Y': material('Y green', '23a03c', 0, .7),
          'A': material('A red', 'b81c26', 0, .7), 'B': material('B yellow', 'd0a208', 0, .7)}
for m in [*LETTER.values(),moulded,sunk]: m.node_tree.nodes.get('Principled BSDF').inputs['Specular IOR Level'].default_value=.15
# The shell is see-through: the light goes through it, a little scattered, over
# what is inside (at the end of the back). R36MAX_CLEAR=0 makes it solid
CLEAR = os.environ.get('R36MAX_CLEAR', '1') == '1'
if CLEAR:
    q=shell.node_tree.nodes.get('Principled BSDF')
    q.inputs['Base Color'].default_value=(*(linear(int(os.environ.get('R36MAX_TINT','949393')[i:i+2],16)/255) for i in (0,2,4)),1)
    q.inputs['Transmission Weight'].default_value=.95
    q.inputs['Roughness'].default_value=.3; q.inputs['IOR'].default_value=1.2
    q.inputs['Coat Roughness'].default_value=.35   # no hard squares of light on the grips
    # One side of it is enough on the web page, where each side is drawn again
    # for what shows through
    shell.use_backface_culling=True

# Rounded rectangles in x/z, counterclockwise. Radii: one value or (upper, lower).
def outline(w,h,r,n=8):
    pts=[]
    top,bottom=r if isinstance(r,tuple) else (r,r)
    for cx,cz,start,radius in [(w/2-top,h/2-top,0,top),(-w/2+top,h/2-top,90,top),(-w/2+bottom,-h/2+bottom,180,bottom),(w/2-bottom,-h/2+bottom,270,bottom)]:
        for j in range(n+1):
            a=math.radians(start+j*90/n)
            pts.append((cx+radius*math.cos(a),cz+radius*math.sin(a)))
    return pts

def mesh(name, verts, faces, mat):
    me=bpy.data.meshes.new(name)
    me.from_pydata(verts,[],faces); me.update()
    ob=bpy.data.objects.new(name,me); scene.collection.objects.link(ob)
    if mat: me.materials.append(mat)
    objects.append(ob)
    return ob

def consistent(ob):
    bpy.context.view_layer.objects.active=ob; ob.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.mesh.normals_make_consistent(inside=False)
    bpy.ops.object.mode_set(mode='OBJECT'); ob.select_set(False)

def normals(ob):
    bpy.context.view_layer.objects.active=ob
    ob.select_set(True)
    mod=ob.modifiers.new('Weighted corner normals','WEIGHTED_NORMAL')
    mod.keep_sharp=True; mod.weight=50
    bpy.ops.object.modifier_apply(modifier=mod.name)
    ob.select_set(False)

def profile(name,rings,mat,cx=0,cz=0):
    # Each ring is (depth y,width,height,corner radius).
    verts=[]
    for y,w,h,r in rings: verts.extend((x+cx,y,z+cz) for x,z in outline(w,h,r))
    n=len(verts)//len(rings)
    faces=[tuple(reversed(range(n))), tuple(range((len(rings)-1)*n,len(rings)*n))]
    for k in range(len(rings)-1):
        for j in range(n):
            a=k*n+j; b=k*n+(j+1)%n
            faces.append((a,b,b+n,a+n))
    ob=mesh(name,verts,faces,mat)
    consistent(ob)
    return ob

def rounded(name,w,h,depth,r,loc,mat,bevel=0):
    x,y,z=loc
    if bevel:
        b=min(bevel,depth/3,(min(r) if isinstance(r,tuple) else r)/2)
        inset=tuple(max(.05,radius-b) for radius in r) if isinstance(r,tuple) else max(.05,r-b)
        rings=[(-depth/2,w-2*b,h-2*b,inset),(-depth/2+b,w,h,r),(depth/2-b,w,h,r),(depth/2,w-2*b,h-2*b,inset)]
    else: rings=[(-depth/2,w,h,r),(depth/2,w,h,r)]
    return profile(name,[(yy+y,ww,hh,rr) for yy,ww,hh,rr in rings],mat,x,z)

def cut(ob,cutter):
    bpy.context.view_layer.objects.active=ob
    mod=ob.modifiers.new('Cut','BOOLEAN'); mod.operation='DIFFERENCE'; mod.solver='EXACT'; mod.object=cutter
    # The cut takes the cutter's own colour, if it has one
    if cutter.data.materials: mod.material_mode='TRANSFER'
    bpy.ops.object.modifier_apply(modifier=mod.name)
    objects.remove(cutter); bpy.data.objects.remove(cutter,do_unlink=True)

def joined(name,parts):
    # One cutter from many, so a row of holes is one boolean
    bpy.ops.object.select_all(action='DESELECT')
    for p in parts: p.select_set(True)
    bpy.context.view_layer.objects.active=parts[0]
    bpy.ops.object.join()
    for p in parts[1:]:
        if p in objects: objects.remove(p)
    parts[0].name=name
    parts[0].select_set(False)
    return parts[0]

def text(name,body,size,loc,mat,rot=(math.pi/2,0,0),heavier=0):
    curve=bpy.data.curves.new(name,'FONT'); curve.body=body; curve.size=size
    curve.align_x='CENTER'; curve.align_y='CENTER'; curve.resolution_u=3; curve.offset=heavier
    ob=bpy.data.objects.new(name,curve); scene.collection.objects.link(ob)
    ob.location=loc; ob.rotation_euler=rot; curve.materials.append(mat)
    bpy.context.view_layer.objects.active=ob; ob.select_set(True)
    bpy.ops.object.convert(target='MESH'); ob.select_set(False); objects.append(ob)
    return ob

def cylinder(name,r,depth,loc,mat,axis='Y',bevel=.12):
    bpy.ops.mesh.primitive_cylinder_add(vertices=48,radius=r,depth=depth,location=loc)
    ob=bpy.context.object; ob.name=name
    if axis=='Y': ob.rotation_euler[0]=math.pi/2
    elif axis=='X': ob.rotation_euler[1]=math.pi/2
    bpy.ops.object.transform_apply(location=False,rotation=True,scale=True)
    if mat: ob.data.materials.append(mat)
    objects.append(ob)
    if bevel:
        mod=ob.modifiers.new('Cap edge','BEVEL'); mod.width=bevel; mod.segments=3
        bpy.ops.object.modifier_apply(modifier=mod.name)
    for p in ob.data.polygons: p.use_smooth=len(p.vertices)==4
    ob.select_set(False)
    return ob

def polished(ob,degrees=32):
    bpy.context.view_layer.objects.active=ob; ob.select_set(True)
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(degrees)); ob.select_set(False)

def inset(pts,d):
    """The closed outline moved in by d, its corners mitred"""
    p=np.array(pts,dtype=float); a=p-np.roll(p,1,0); b=np.roll(p,-1,0)-p
    a/=np.linalg.norm(a,axis=1)[:,None]; b/=np.linalg.norm(b,axis=1)[:,None]
    area=np.sum(p[:,0]*np.roll(p[:,1],-1)-np.roll(p[:,0],-1)*p[:,1]); k=1 if area>0 else -1
    na=k*np.stack([-a[:,1],a[:,0]],1); nb=k*np.stack([-b[:,1],b[:,0]],1); m=na+nb
    m/=np.linalg.norm(m,axis=1)[:,None]
    return p+m*(d/np.clip(np.sum(m*na,axis=1),.6,None))[:,None]
def loft(name,pts,rings,mat):
    """A solid on one outline: rings of (how far in, depth y), back to front"""
    verts=[]
    for d,y in rings: verts.extend((float(x),y,float(z)) for x,z in (inset(pts,d) if d else pts))
    n=len(pts); k=len(rings)
    faces=[tuple(range(n)),tuple(range((k-1)*n,k*n))]+[(i*n+j,i*n+(j+1)%n,(i+1)*n+(j+1)%n,(i+1)*n+j) for i in range(k-1) for j in range(n)]
    ob=mesh(name,verts,faces,mat); consistent(ob); return ob
def prism(name,pts,y0,y1,mat): return loft(name,pts,[(0,y1),(0,y0)],mat)
def cushion(name,pts,rear,front,edge,mat,dome=0):
    """A key cap: its front edge round, its face `dome` higher in the middle"""
    rings=[(0,rear)]+[(edge*(1-math.cos(t)),front+edge*(1-math.sin(t))) for t in np.radians(np.linspace(0,90,6))]
    if not dome: ob=loft(name,pts,rings,mat)
    else:
        # Its face: the outline shrunk towards its middle and rounder there, rising to it
        top=inset(pts,edge); mid=top.mean(axis=0); n=len(pts)
        loops=[(inset(pts,d) if d else np.array(pts,dtype=float),y) for d,y in rings]
        out=top-mid; far=np.hypot(out[:,0],out[:,1]); even=out/far[:,None]*far.mean()
        loops+=[(mid+k*(k*out+(1-k)*even),front-dome*(1-k*k)) for k in (.88,.72,.52,.3,.12)]
        verts=[(float(x),y,float(z)) for p,y in loops for x,z in p]+[(float(mid[0]),front-dome,float(mid[1]))]
        faces=[tuple(range(n))]+[(i*n+j,i*n+(j+1)%n,(i+1)*n+(j+1)%n,(i+1)*n+j) for i in range(len(loops)-1) for j in range(n)]
        last=(len(loops)-1)*n; faces+=[(last+j,last+(j+1)%n,len(verts)-1) for j in range(n)]
        ob=mesh(name,verts,faces,mat); consistent(ob)
    polished(ob,40); return ob
def lathe(name,points,x,z,mat,n=72):
    """Turned about the y axis: (radius, depth y) from the front's middle round to the rear's"""
    verts=[(x,points[0][1],z)]; k=len(points)-2
    for r,y in points[1:-1]: verts+=[(x+r*math.cos(t),y,z+r*math.sin(t)) for t in np.radians(np.arange(n)*360/n)]
    verts.append((x,points[-1][1],z)); last=len(verts)-1
    faces=[(0,1+j,1+(j+1)%n) for j in range(n)]+[(last,1+(k-1)*n+(j+1)%n,1+(k-1)*n+j) for j in range(n)]
    faces+=[(1+i*n+j,1+i*n+(j+1)%n,1+(i+1)*n+(j+1)%n,1+(i+1)*n+j) for i in range(k-1) for j in range(n)]
    ob=mesh(name,verts,faces,mat); consistent(ob); polished(ob,40); return ob

# The measures (src/device/r36max_measures.h), from the body's middle
M={k:float(v) for k,v in re.findall(r'^#define R36MX_(\w+)\s+(-?[\d.]+)f?\b',
                                    (ROOT/'src/device/r36max_measures.h').read_text(encoding='utf-8'),re.M)}
# Read off the pictures, where that file still has an earlier number: the thin
# part and the side keys from the two sides, L1 and R1 from the back, the
# football and the pitch from the front
M.update(THIN=14.0,GRILLE_Z=-21.0,FN_R=4.5,POWER_R=4.2,SIDE_W=4.3,SIDE_IN=7.8,L1_X=31.8)
W,H=M['BODY_W'],M['BODY_H']
FRONT=-M['DEPTH']/2     # the face; a depth below is behind it
PARTING=11.0            # the seam between the two halves (the sides)
RT,RB=M['CORNER_TOP'],M['CORNER_BOT']

# ---- The body ----------------------------------------------------------------
# How deep it is, from the face. Two grips stand on the lower half, a flat
# floor between them, and a ledge ends them under the shoulders. All of it was
# read off the outlines of the sides, the back and the bottom edge.
THIN=M['THIN']; LIP=32.5; FLOOR=20.4
SIDE=12.5               # where the grips leave the side wall, just behind the seam
def table(xs,ys,sigma=1.0):
    t=np.arange(-95,95,.05); v=np.interp(t,xs,ys)
    k=np.exp(-.5*(np.arange(-100,101)*.05/sigma)**2); k/=k.sum()
    v=np.convolve(np.pad(v,100,mode='edge'),k,'valid')
    return lambda q: np.interp(q,t,v)
# A grip's back from its bottom end up: 32 deep, 24.5 at the waist, 32.4 at the lip
grip=table([-58.5,-55.6,-53.2,-50.7,-48.3,-45.8,-43.4,-40.9,-38.5,-36.1,-33.6,-31.2,-28.7,-26.3,-23.8,-21.4,-18.9,-16.5,-14.1,-11.6,-9.0],
           [32.0,31.9,31.4,30.8,29.9,28.9,27.9,27.1,26.1,25.3,24.8,24.5,24.6,25.1,25.7,26.6,27.7,28.9,30.2,31.5,LIP],.8)
# The floor's half width: 3.5 at its top, 8.4 at the waist, 7.3 lower down and
# wider again at the bottom edge
wall=table([-74.5,-69.4,-66,-58,-50,-43,-36,-20,-14.5,-6,2.7],[10.5,8.7,7.6,7.3,7.5,7.9,8.3,8.4,7.1,5.5,3.5],1.2)
CREST=24.4              # where a grip is at its fullest, out from the middle
# From the floor to the crest: steep under the ledge, near a plain slope at the
# bottom end (1 a straight side, more a rounder one)
bulge=table([-62,-50,-30,-9],[1.25,1.3,1.8,3.0],3)
# From the crest to the side: how much of the depth is left, at the bottom end
# and under the ledge
OUTER=np.linspace(0,1,21)
def outer(points):
    xs,ys=zip(*points); return np.interp(OUTER,xs,ys)
LOW =outer([(0,1),(.1,.985),(.21,.94),(.35,.86),(.5,.765),(.62,.65),(.737,.52),(.854,.34),(.91,.24),(.97,.1),(1,0)])
HIGH=outer([(0,1),(.15,.99),(.363,.945),(.5,.885),(.643,.8),(.79,.66),(.86,.56),(.93,.42),(.97,.28),(1,0)])
blend=table([-55,-14],[0,1],4)
# The ledge: its rim is highest in the middle, 13 lower at the outer sides. As
# the sides show it, the back comes down to the rim from the thin part, slowly
# and then steeply; `rise` is how much higher that whole slope sits at a width
slope=table([-10.9,-10.6,-10.3,-9.8,-9,-7.5,-5.5,-2.5,1.2,3.5,6.5,10.5,14,17.5],[36,33,30,28,26,24,22,20,18,17,16,15,14.4,THIN],.5)
rise=table([0,3.3,5,7.3,9.8,12.2,15,20,25,30,35,38,42],[6.8,6.7,6.7,6.5,5.5,4.6,3.5,2.2,1.3,.7,.4,-.1,-.5],.8)
def half_width(z):
    """The outline's half width at a height, its bottom corners round"""
    q=np.clip(-(H/2-RB)-z,0,RB); return W/2-RB+np.sqrt(np.clip(RB*RB-q*q,0,None))
def end(ax,z,part):
    """How the back rounds off towards the bottom edge: a quarter of an ellipse
    16.5 long on the grips (the sides), 6 on the floor (GUESS)"""
    a=6+10.5*part; t=np.clip(a-(z+H/2),0,None)/a
    return np.sqrt(np.clip(1-t*t,0,None))
def sides(ax,z):
    """A grip's two sides, from the floor up to its crest and down to the edge"""
    w=wall(z); full=grip(z)
    u=np.clip((ax-w)/(CREST-w),0,1); part=1-(1-u)**bulge(z)
    v=np.clip((ax-CREST)/(half_width(z)-CREST),0,1)
    b=blend(z); left=(1-b)*np.interp(v,OUTER,LOW)+b*np.interp(v,OUTER,HIGH)
    return SIDE+(FLOOR+(full-FLOOR)*part-SIDE)*left*end(ax,z,part)
SOFT=[(k*.5,math.exp(-.5*(k*.5)**2)) for k in range(-4,5)]
def grips(x,z):
    """The grips' depth, the crest where the two sides meet made round"""
    ax=np.abs(x); wide=2.6*np.exp(-((ax-CREST)/7)**2)
    return sum(k*sides(ax+s*wide,z) for s,k in SOFT)/sum(k for _,k in SOFT)
ROUND=1.5               # the thin part's back edge
def slant(x,z):
    """The slope over the ledge at (x, z); the thin part starts at one height all across"""
    return slope(z-rise(np.abs(x))*np.clip((16-z)/12,0,1))
def deep(x,z,d=99.0):
    """The back's depth at (x, z), d in from the outline"""
    a=grips(x,z); t=np.clip(ROUND-d,0,None)
    b=slant(x,z)-(ROUND-np.sqrt(np.clip(ROUND*ROUND-t*t,0,None)))
    k=.9                # the rim's round
    h=np.clip(k-np.abs(a-b),0,None)/k
    return np.minimum(a,b)-h*h*k*.25

@functools.lru_cache(maxsize=None)
def rim(ax,round_off=0.0):
    """The height of the ledge's rim at a width: where the slope meets the grips"""
    zs=np.arange(-14,16,.02); x=np.full(len(zs),float(ax))
    gap=slant(x,zs)-round_off-grips(x,zs); i=np.argmax(gap<0); return float(zs[i])
def edge_rim(d):
    """The rim's height d in from the outline, where the thin part's edge
    is round: it climbs there, and the last half millimetre does not show it"""
    d=max(d,.45); t=max(ROUND-d,0); return rim(round(W/2-d,3),ROUND-math.sqrt(ROUND*ROUND-t*t))

def ring(d,corner=12):
    """The outline d in from the body's edge, counterclockwise from the top
    right corner's right end: as many points at every d, closer together on
    the sides where the ledge's rim runs down them, and following it, so two
    rings join point to point and the rim is one clean line"""
    pts=[]
    for sx,sz,start,r0 in [(1,1,0,RT),(-1,1,90,RT),(-1,-1,180,RB),(1,-1,270,RB)]:
        r=max(r0-d,.3); cx,cz=sx*(W/2-d-r),sz*(H/2-d-r)
        pts.append([(cx+r*math.cos(math.radians(start+j*90/corner)),cz+r*math.sin(math.radians(start+j*90/corner))) for j in range(corner+1)])
    on=edge_rim(LAST); near=np.array([-.15,-.45,-.8,-1.2,-1.7,-2.3,-3,-3.9,-5,-6.4,-8,-10])
    heights=np.concatenate([np.arange(70,on+17,-4.0),on+np.array([15,13,11.5]),on-near[::-1],[on],on+near,np.arange(on-11.5,-62,-1.5)])
    heights=heights+(edge_rim(d)-on)*np.interp(heights,[on-28,on,on+40],[0,1,0])
    out=list(pts[0]); n=round((W-2*RT)/2.5)
    line=lambda a,b,n: [(a[0]+(b[0]-a[0])*k/n,a[1]+(b[1]-a[1])*k/n) for k in range(1,n)]
    out+=line(pts[0][-1],pts[1][0],n)+pts[1]+[(-(W/2-d),z) for z in heights]
    out+=pts[2]+line(pts[2][-1],pts[3][0],round((W-2*RB)/1.2))+pts[3]+[(W/2-d,z) for z in heights[::-1]]
    return np.array(out)
def within(x,z,d):
    """Is (x, z) d or more in from the outline"""
    r=RT if z>0 else RB
    qx,qz=abs(x)-(W/2-r),abs(z)-(H/2-r)
    return math.hypot(max(qx,0),max(qz,0))+min(max(qx,qz),0)-r<=-d

LAST=1.7     # the last ring in; the grid of points is inside it
def shell_body():
    rings=[]
    f=1.5   # the front edge's round (the sides)
    for a in np.radians(np.linspace(0,90,5)):
        p=ring(f*(1-math.sin(a))); rings.append((p,np.full(len(p),f*(1-math.cos(a)))))
    p=ring(0); rings.append((p,np.full(len(p),PARTING-.6)))
    for d in (0,.02,.07,.16,.3,.45,.6,.75,.9,1.05,1.2,1.35,1.5,LAST):
        p=ring(d); rings.append((p,deep(p[:,0],p[:,1],d)))
    n=len(rings[0][0]); assert all(len(p)==n for p,_ in rings)
    verts=[(x,FRONT+float(y),z) for p,ys in rings for (x,z),y in zip(p,ys)]
    faces=[tuple(range(n))]
    for k in range(len(rings)-1):
        for j in range(n):
            a=k*n+j; b=k*n+(j+1)%n; faces.append((a,a+n,b+n,b))
    # Inside the last ring: points in rows, joined to it. Near the ledge a row
    # follows the rim, so its edge is one clean line; lower down each row's
    # points follow the grips' inner sides
    last=len(rings)-1; loop=rings[last][0]
    half=np.concatenate([np.linspace(0,1,4)[1:],1+np.linspace(0,1,15)[1:],2+np.linspace(0,1,20)[1:]])
    def width(c,z):
        w=float(wall(z))
        return w*c if c<=1 else w+(CREST-w)*(c-1) if c<=2 else CREST+(W/2-LAST-.4-CREST)*(c-2)
    offsets=[-8.5,-6.8,-5.4,-4.2,-3.2,-2.4,-1.8,-1.3,-.9,-.6,-.35,-.15,.05,.25,.45,.7,1.0,1.4,1.9,2.5,3.2,4.1,5.2,6.5,8,9.7]
    rows=[]
    low=np.concatenate([-H/2+LAST+np.array([.6,1.3,2.1,3.0,4.0,5.1,6.3,7.6,9.0,10.5,11.9]),np.arange(-60,-20,1.6)])
    for z in low: rows.append([(width(c,z),float(z)) for c in np.concatenate([[0],half])])
    cols=[width(c,-3.0) for c in np.concatenate([[0],half])]
    def along(c,o):
        # The point of column c on the row o over the rim: the columns bend with the floor's edge
        z=-3.0
        for _ in range(12): z=.5*z+.5*(rim(width(c,min(z,2.7)))+o)
        return width(c,min(z,2.7)),z
    # From the straight rows over to the rim's, which is far higher in the middle
    near=[along(c,offsets[0]) for c in np.concatenate([[0],half])]
    for k in (.14,.29,.44,.59,.73,.87):
        row=[]
        for c,(_,top) in zip(np.concatenate([[0],half]),near):
            z=-20.6+(top+20.6)*k; row.append((width(c,z),z))
        rows.append(row)
    rows_low=len(rows)
    for o in offsets: rows.append([along(c,o) for c in np.concatenate([[0],half])])
    for z in (16.5,18.5,22,28,36,45,54,63,69): rows.append([(x,float(z)) for x in cols[::3]])
    grid=[]; edges=[]
    for i,row in enumerate(rows):
        for s in (1,-1):
            before=None
            for x,z in row:
                if s<0 and x==0: before=row_mid if row_mid is not None else None; continue
                at=None
                if within(x,z,LAST+.3) and not (rows_low<=i<rows_low+len(offsets) and z>15.8):
                    at=len(grid); grid.append((s*x,z))
                if s>0 and x==0: row_mid=at
                if at is not None and before is not None: edges.append((before,at))
                before=at
    flat=[Vector(q) for q in loop]+[Vector(q) for q in grid]
    vs,_,tris,orig,_,_=delaunay_2d_cdt(flat,[(n+a,n+b) for a,b in edges],[tuple(range(n))],1,1e-5)
    assert len(vs)==len(flat),'the back: points merged or lines crossed (%d, %d)'%(len(vs),len(flat))
    at=[last*n+j for j in range(n)]
    for x,z in grid:
        at.append(len(verts)); verts.append((x,FRONT+float(deep(x,z)),z))
    faces+=[tuple(at[i] for i in t) for t in tris]
    ob=mesh('Black plastic shell',verts,faces,shell); consistent(ob)
    return ob
body=shell_body()

# The seam where the two halves meet, a hairline round the sides
def seam_line():
    rows=[ring(-.32),ring(.45)]; n=len(rows[0])
    verts=[(p[j][0],FRONT+PARTING+dy,p[j][1]) for j in range(n) for p,dy in ((rows[1],-.14),(rows[1],.14),(rows[0],.14),(rows[0],-.14))]
    faces=[(4*j+a,4*j+(a+1)%4,4*((j+1)%n)+(a+1)%4,4*((j+1)%n)+a) for j in range(n) for a in range(4)]
    ob=mesh('Seam cutter',verts,faces,seam); consistent(ob); return ob
cut(body,seam_line())

def ribbon(name,pts,width,y0,y1,mat,closed=False):
    """A line of straight pieces on the face, mitred, as one solid `width`
    wide from depth y0 to y1"""
    pts=[Vector(p) for p in pts]; n=len(pts); left=[]; right=[]
    for i,p in enumerate(pts):
        a=(p-pts[i-1]).normalized() if closed or i else None
        b=(pts[(i+1)%n]-p).normalized() if closed or i<n-1 else None
        a=a or b; b=b or a
        m=Vector((-a.y-b.y,a.x+b.x)).normalized(); m*=width/2/max(.5,m.dot(Vector((-a.y,a.x))))
        left.append(p+m); right.append(p-m)
    verts=[(q.x,y,q.y) for i in range(n) for q,y in ((left[i],y0),(right[i],y0),(right[i],y1),(left[i],y1))]
    faces=[(4*i+a,4*i+(a+1)%4,4*((i+1)%n)+(a+1)%4,4*((i+1)%n)+a) for i in range(n if closed else n-1) for a in range(4)]
    if not closed: faces+=[(0,1,2,3),(4*n-1,4*n-2,4*n-3,4*n-4)]
    ob=mesh(name,verts,faces,mat); consistent(ob); return ob
def ringline(name,x,z,r,width,y0,y1,mat,start=0,end=360,n=72):
    full=end-start>=360
    ts=np.radians(np.linspace(start,end,n+1))[:n if full else n+1]
    return ribbon(name,[(x+r*math.cos(t),z+r*math.sin(t)) for t in ts],width,y0,y1,mat,full)

# ---- The glass and the screen --------------------------------------------------
# The glass stands half a millimetre out of the face (the sides and the front)
gw,gh,gz,go=M['GLASS_W'],M['GLASS_H'],M['GLASS_Z'],.5
cut(body,rounded('Glass recess cutter',gw+.5,gh+.5,1.6,1.0,(0,FRONT,gz),seam))
rounded('Black glass',gw,gh,1.3,.8,(0,FRONT-go+.65,gz),glass,.15)
# The lit screen, 4.0 in and square, in the glass's middle. A separate named
# mesh, so site/pixel2.js can draw the launcher on it.
display=material('Display','080b08',0,.5)
p=display.node_tree.nodes.get('Principled BSDF')
p.inputs['Emission Color'].default_value=(.01,.01,.01,1)
p.inputs['Emission Strength'].default_value=1
sw=sh=M['SCREEN']; sy=FRONT-go-.01
screen=mesh('Screen',[(-sw/2,sy,gz-sh/2),(sw/2,sy,gz-sh/2),(sw/2,sy,gz+sh/2),(-sw/2,sy,gz+sh/2)],[(0,1,2,3)],display)
uv=screen.data.uv_layers.new(name='UVMap')
for i,co in enumerate([(0,0),(1,0),(1,1),(0,1)]): uv.data[i].uv=co

# ---- The keys --------------------------------------------------------------------
# The d-pad: 22 across, its arms 7.5 wide with round ends, a line from its
# middle to each inner corner, an arrow and a bar sunk in each arm
dx,dz,half,arm,DOUT=M['DPAD_X'],M['DPAD_Z'],11.0,3.6,2.1
def cross(half,arm,r):
    """The d-pad's outline, its arms' ends rounded by r"""
    pts=[]
    for i in range(4):
        t=i*math.pi/2
        one=[(half-r+r*math.cos(a),arm-r+r*math.sin(a)) for a in np.radians(np.linspace(0,90,7))]
        one=[(half-r+r*math.cos(a),-arm+r+r*math.sin(a)) for a in np.radians(np.linspace(-90,0,7))]+one+[(arm,arm)]
        pts+=[(dx+x*math.cos(t)-z*math.sin(t),dz+x*math.sin(t)+z*math.cos(t)) for x,z in one]
    return pts
cut(body,prism('D-pad socket cutter',cross(half+.4,arm+.4,1.4),FRONT-1,FRONT+1.6,None))
prism('D-pad socket',cross(half+.38,arm+.38,1.38),FRONT+1.2,FRONT+1.5,bowls)
pad=cushion('D-pad',cross(half,arm,1.1),FRONT+1.3,FRONT-DOUT,.45,plastic)
turned=lambda pts,t: [(dx+x*math.cos(t)-z*math.sin(t),dz+x*math.sin(t)+z*math.cos(t)) for x,z in pts]
marks=[ribbon('D-pad line %d'%i,turned([(.0,.0),(arm-.25,arm-.25)],i*math.pi/2),.3,FRONT-DOUT-1,FRONT-DOUT+.3,sunk) for i in range(4)]
for i in range(4):
    marks.append(prism('D-pad arrow %d'%i,turned([(-1.9,6.6),(1.9,6.6),(0,9.9)],i*math.pi/2),FRONT-DOUT-1,FRONT-DOUT+.25,sunk))
    marks.append(prism('D-pad bar %d'%i,turned([(-2,5.05),(2,5.05),(2,5.75),(-2,5.75)],i*math.pi/2),FRONT-DOUT-1,FRONT-DOUT+.25,sunk))
for m in marks: cut(pad,m)
polished(pad,40)

# A B X Y: square caps with round corners
def square(x,z,half,r,n=8): return [(x+px_,z+pz) for px_,pz in outline(2*half,2*half,r,n)]
fr,fo=M['KEY_R'],2.1
for name in 'ABXY':
    x,z=M[name+'_X'],M[name+'_Z']
    cut(body,prism(name+' bore',square(x,z,fr+.1,2.2),FRONT-1,FRONT+1.6,None))
    prism(name+' socket',square(x,z,fr+.08,2.18),FRONT+1.2,FRONT+1.5,bowls)
    cushion(name+' key',square(x,z,fr-.25,1.9),FRONT+1.3,FRONT-fo,.45,plastic)
    text(name+' marking',name,5.6,(x,FRONT-fo-.02,z),LETTER[name],heavier=.2)

# FN is the football: a black dome, five white patches round a black one
bz,br=M['FN_Z'],M['FN_R']
BALL_LOW,BALL_TOP=2.0,3.85           # how far its edge and its middle stand out (the bottom edge)
BALL=((br-.1)**2+(BALL_TOP-BALL_LOW)**2)/(2*(BALL_TOP-BALL_LOW))
dome=lambda r,more=0: FRONT-BALL_TOP+BALL-math.sqrt((BALL+more)**2-r*r)
cut(body,cylinder('Football bore',br+.3,3.2,(0,FRONT,bz),None,bevel=0))
cylinder('Football socket',br+.28,.3,(0,FRONT+1.45,bz),bowls,bevel=.1)
lathe('Football',[(0,dome(0))]+[(r,dome(r)) for r in np.linspace(.4,br-.1,10)]+[(br,FRONT-BALL_LOW+.25),(br,FRONT+1.3),(0,FRONT+1.3)],0,bz,ballblack)
def patch(name,cx,cz,r,turn):
    """A white six-sided patch laid on the dome"""
    corners=[(cx+r*math.cos(turn+i*math.pi/3),cz+r*math.sin(turn+i*math.pi/3)) for i in range(6)]
    edge=[tuple(np.array(corners[i])+(np.array(corners[(i+1)%6])-np.array(corners[i]))*k/3) for i in range(6) for k in range(3)]
    verts=[]; rows=[(0,.05),(.5,.05),(.93,.05),(1,-.02)]
    for k,more in rows[1:]: verts+=[(cx+(x-cx)*k,dome(math.hypot(cx+(x-cx)*k,cz+(z-cz)*k),more),bz+cz+(z-cz)*k) for x,z in edge]
    n=len(edge); verts.append((cx,dome(math.hypot(cx,cz),.05),bz+cz))
    faces=[(3*n,j,(j+1)%n) for j in range(n)]+[(i*n+j,(i+1)*n+j,(i+1)*n+(j+1)%n,i*n+(j+1)%n) for i in range(2) for j in range(n)]
    ob=mesh(name,verts,faces,ballwhite)
    if sum(q.normal.y*q.area for q in ob.data.polygons)>0: ob.data.flip_normals()
    polished(ob,40)
for i in range(5):
    t=math.radians(126+72*i); patch('Football patch %d'%i,2.58*math.cos(t),2.58*math.sin(t),1.52,t+math.pi/6)

# SELECT and START are hearts; their words and FN's are moulded in the face
HEART=[(0,2.3),(.55,2.62),(1.25,2.87),(2.0,2.82),(2.7,2.45),(3.2,1.85),(3.38,1.15),(3.22,.45),(2.75,-.2),(1.6,-1.35),(.45,-2.5),(.18,-2.75)]
HEART=HEART+[(0,-2.85)]+[(-x,z) for x,z in HEART[:0:-1]]
def rounder(pts,times=2):
    """The closed outline with each corner cut finer, for a smooth curve"""
    p=np.array(pts,dtype=float)
    for _ in range(times): q=np.roll(p,-1,0); p=np.stack([.75*p+.25*q,.25*p+.75*q],1).reshape(-1,2)
    return p
for name,side in (('SELECT',-1),('START',1)):
    x,z=side*(M['SEL_X']+.2),M['SEL_Z']
    shape=rounder([(x+a,z+b) for a,b in HEART],1)
    cut(body,prism(name+' bore',inset(shape,-.35),FRONT-1,FRONT+1.6,None))
    prism(name+' socket',inset(shape,-.33),FRONT+1.2,FRONT+1.5,bowls)
    cushion(name+' key',shape,FRONT+1.3,FRONT-2.0,.4,plastic,.4)
    text(name+' word',name,2.25,(x,FRONT-.02,-50.1),moulded)
text('FN word','FN',2.1,(0,FRONT-.02,-28.9),moulded)
cut(body,cylinder('Light hole',.45,1.6,(0,FRONT,M['LED_Z']),black,bevel=0))

# The speaker is a football pitch: its outline and halfway line are fine
# grooves, the penalty areas and the centre circle are open
PZ=M['GRILLE_Z']; PW,PH,BAND=10.1,6.1,.46
GW,GD=.2,.3   # GUESS: a groove's depth
pitch=[]
for s in (-1,1):
    pitch.append(ribbon('Pitch half',[(s*BAND,PZ-PH),(s*PW,PZ-PH),(s*PW,PZ+PH),(s*BAND,PZ+PH)],GW,FRONT-1,FRONT+GD,seam,True))
cut(body,joined('Pitch line cutter',pitch))
DEEP=1.5      # GUESS: how deep the openings look
for s in (-1,1):
    area_=[(s*a,PZ+b) for a,b in [(10.0,4.85),(6.05,4.85),(6.05,-4.85),(10.0,-4.85),(10.0,-2.75),(8.15,-2.75),(8.15,2.75),(10.0,2.75)]]
    turn=lambda r: math.degrees(math.asin(BAND/r))
    arc=[(4.05*math.sin(t),4.05*math.cos(t)) for t in np.radians(np.linspace(turn(4.05),180-turn(4.05),37))]
    arc+=[(2.5*math.sin(t),2.5*math.cos(t)) for t in np.radians(np.linspace(180-turn(2.5),turn(2.5),31))]
    cut(body,prism('Penalty area cutter',area_,FRONT-1,FRONT+DEEP,black))
    cut(body,prism('Centre circle cutter',[(s*a,PZ+b) for a,b in arc],FRONT-1,FRONT+DEEP,black))

# ---- The sticks -------------------------------------------------------------------
# A round bowl in the face, a neck and a wide cap with a round rim that stands
# 4.2 out of the face, a ring and four notches in its top (front and sides)
def stick(name,x,z):
    well,cap,out=M['STICK_WELL'],M['STICK_CAP'],4.2
    DEEP=4.0   # GUESS: the bowl's floor, behind the face
    bowl=lathe(name+' bowl',[(0,FRONT+DEEP),(5.5,FRONT+DEEP),(7.6,FRONT+DEEP-.35),(9.4,FRONT+DEEP-1.3),(10.5,FRONT+DEEP-2.7),(well,FRONT),(well,FRONT-1),(0,FRONT-1)],x,z,bowls)
    cut(body,bowl)
    lathe(name+' neck',[(0,FRONT-1.5),(3.4,FRONT-1.5),(3.4,FRONT+1.6),(4.6,FRONT+DEEP-.6),(5.0,FRONT+DEEP+.2),(0,FRONT+DEEP+.2)],x,z,plastic)
    f=FRONT-out; k=cap/7.5
    top=lathe(name+' stick cap',[(0,f),(1.5*k,f+.03),(3*k,f+.13),(4.3*k,f+.3),(5.0*k,f+.48),(5.15*k,f+.7),(5.35*k,f+.7),(5.5*k,f+.5),(6.1*k,f+.48),(6.7*k,f+.68),(7.2*k,f+1.15),(7.45*k,f+1.7),
                       (cap,f+2.1),(7.4*k,f+2.6),(7.05*k,f+3.1),(6.4*k,f+3.4),(5.5*k,f+3.5),(3.5,f+3.5),(0,f+3.5)],x,z,rubber)
    cut(top,joined(name+' notch cutter',[ribbon(name+' notch',[(x+a*math.cos(t),z+a*math.sin(t)) for a in (5.2*k,7.2*k)],.35,f-1,f+.95,sunk) for t in np.radians([0,90,180,270])]))
    polished(top,40)
stick('Left',-M['STICK_X'],M['STICK_Z'])
stick('Right',M['STICK_X'],M['STICK_Z'])

# ---- The sides ----------------------------------------------------------------------
EDGE=W/2
def sidepiece(name,w,h,depth,r,side,y,z,mat,surface):
    ob=rounded(name,w,h,depth,r,(0,0,0),mat,min(.2,depth/3) if mat is plastic else min(.12,depth/3))
    ob.rotation_euler=(0,0,side*math.pi/2)
    ob.location=(side*surface,y,z)
    return ob
def on_side(name,body_text,size,side,y,z,mat,out=.02,upright=False):
    """A word on a side: its top towards the face, or towards the top edge"""
    ob=text(name,body_text,size,(0,0,0),mat,(0,0,0))
    up=Vector((0,0,1)) if upright else Vector((0,-1,0)); n=Vector((side,0,0)); r=up.cross(n)
    ob.matrix_world=Matrix.Translation((side*(EDGE+out),y,z))@Matrix((r,up,n)).transposed().to_4x4()
    return ob
KEY_Y,KEY_W,KEY_OUT=FRONT+M['SIDE_IN'],M['SIDE_W']-.35,.5
def sidekey(name,side,z,length,width=KEY_W):
    cut(body,sidepiece(name+' bore',width+.35,length+.35,3,.75,side,KEY_Y,z,seam,EDGE))
    sidepiece(name,width,length,1.9,.6,side,KEY_Y,z,plastic,EDGE+KEY_OUT-.95)
# Left: POWER, and under it RESET, a smaller key with an R on it
sidekey('POWER',-1,M['POWER_Z'],2*M['POWER_R']-.35)
sidekey('RESET',-1,M['RESET_Z'],6.0)        # 6.3 long in its hole, 4.3 wide
on_side('RESET mark','R',2.0,-1,KEY_Y,M['RESET_Z'],sunk,KEY_OUT+.02,True)
arc=[[(r*math.sin(t),r*math.cos(t)) for t in np.radians(np.linspace(38,322,40))] for r in (1.0,.74)]
px=-(EDGE+KEY_OUT+.02); loop=arc[0]+arc[1][::-1]; n=len(arc[0])
mesh('POWER ring',[(px,KEY_Y-u,M['POWER_Z']+v) for u,v in loop],[(i,i+1,2*n-2-i,2*n-1-i) for i in range(n-1)],sunk)
mesh('POWER bar',[(px,KEY_Y-u,M['POWER_Z']+v) for u,v in ((-.13,.1),(.13,.1),(.13,1.25),(-.13,1.25))],[(0,1,2,3)],sunk)
# Right: the volume, two keys end to end in one hole
VZ,VL=M['VOL_Z'],2*M['VOL_R']
cut(body,sidepiece('Volume bore',KEY_W,2*VL+.5,3,.75,1,KEY_Y,VZ,seam,EDGE))
for s,z in ((1,VZ+VL/2),(-1,VZ-VL/2)):
    sidepiece('Volume up' if s>0 else 'Volume down',KEY_W-.35,VL-.25,1.9,.6,1,KEY_Y,z,plastic,EDGE+KEY_OUT-.95)
for name,z,bars in (('Volume up mark',VZ+4.2,((2.6,.35),(.35,2.6))),('Volume down mark',VZ-3.0,((2.6,.35),))):
    for w,h in bars: sidepiece(name,w,h,.04,.1,1,KEY_Y,z,sunk,EDGE+KEY_OUT+.01)
# A card slot on each side near half the height, a finger's scoop behind its
# middle and its word behind that. The left one's word is read off a picture;
# the right one's is a GUESS
SLOT_IN,SLOT_L=6.1,11.0
for side,z,word in ((-1,1.1,'TF-2'),(1,.5,'TF-1')):
    y=FRONT+SLOT_IN
    cut(body,sidepiece('Card slot cutter',1.05,SLOT_L,3,.2,side,y,z,black,EDGE))
    bpy.ops.mesh.primitive_uv_sphere_add(segments=48,ring_count=24,radius=1,location=(side*(EDGE+.25),y+.25,z))
    scoop=bpy.context.object; scoop.name='Card slot scoop'; scoop.scale=(1.0,1.75,2.9); bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    objects.append(scoop); scoop.data.materials.append(shell); scoop.select_set(False)
    cut(scoop,rounded('Scoop half',8,12,4,.1,(side*EDGE,y-2,z),None)); cut(body,scoop)
    sidepiece('Card slot interior',.95,SLOT_L-.1,.1,.18,side,y,z,black,EDGE-1.15)
    on_side('Card slot word',word,2.0,side,FRONT+9.4,z,moulded)

# ---- The shoulders --------------------------------------------------------------------
# Four black paddles over the ledge, L2 and R2 inside and higher, L1 and R1
# outside. Each is its outline from the side, (behind the face, height) from its
# top end down the back to the lip and up its inside, as wide as the key, its
# lip round when seen from the bottom edge. Towards the outside each one comes
# lower, as the ledge does.
PADDLE={'1':dict(back=[(13.0,12.6),(16.1,12.6),(18.5,10.1),(19.3,7.6),(20.5,4.8),(22,2.4),(24,.3),(26,-.8),(28,-1.3),(31.0,-1.3)],
                 under=[(13.0,11.4),(14.5,10.6),(16.5,7.1),(18,3.4),(20,-.1),(22.5,-3.2),(25,-5.3),(28,-6.4),(31.0,-6.9)],fall=.185,lean=0,lip=7.0,mid=5.6),
        '2':dict(back=[(13.0,15.5),(16.3,15.5),(20.1,11.4),(20.9,9.6),(22,7.4),(23.3,5.7),(24.5,4.6),(26.3,3.4),(28,2.6),(29.9,2.2)],
                 under=[(13.0,14.0),(14.5,13.3),(16.3,10.8),(18,7.3),(20,4.0),(22.5,.7),(24.5,-1.4),(27,-3.1),(29.9,-3.7)],fall=.085,lean=0,lip=6.2,mid=8.3)}
def smooth(pts,start):
    """A curve through the points, straight before `start`: height at a depth"""
    p=np.array(pts,dtype=float); y=np.linspace(p[0,0],p[-1,0],400); z=np.interp(y,p[:,0],p[:,1])
    k=np.exp(-.5*(np.arange(-30,31)*(y[1]-y[0])/.45)**2); k/=k.sum()
    soft=np.convolve(np.pad(z,30,mode='reflect',reflect_type='odd'),k,'valid')
    t=np.clip((y-start)/1.2,0,1); z=z*(1-t)+soft*t
    return lambda q: np.interp(q,y,z)
def section(q,reach):
    """A paddle's outline at a width where it reaches `reach` deep: its back,
    a round edge, the lip's face, a round edge, its underside"""
    back,under=smooth(q['back'],20.1),smooth(q['under'],14.5); r,s=1.0,1.6      # the lower corner is sharp, so its round is larger
    bend=lambda a,c,b: [tuple((1-u)**2*np.array(a)+2*u*(1-u)*np.array(c)+u*u*np.array(b)) for u in np.linspace(0,1,6)]
    out=[(13.0,float(back(13.0))),(16.3 if q['lip']<7 else 16.1,float(back(16.1)))]
    out+=[(y,float(back(y))) for y in np.linspace(17.2,reach-r,22)[:-1]]
    out+=bend((reach-r,back(reach-r)),(reach,back(reach)),(reach,back(reach)-r))
    out+=bend((reach,under(reach)+s),(reach,under(reach)),(reach-s,under(reach-s)))
    out+=[(y,float(under(y))) for y in np.linspace(reach-s,13.0,18)[1:]]
    return [(float(a),float(b)) for a,b in out]
def paddle(name,side,x,w,q):
    deepest=q['back'][-1][0]; e=.42      # its side edges' round
    def reach(s): return deepest-q['lip']*(1-math.sqrt(max(0,1-(s/(w/2+.12))**2)))
    line=[(-(w/2-e*(1-math.cos(t))),e*(1-math.sin(t))) for t in np.radians([0,15,35,60,90])]
    line+=[((w/2-e)*math.sin(t),0) for t in np.radians(np.linspace(-80,80,21))]
    line+=[(-s,d) for s,d in line[:5][::-1]]
    v=[]
    for s,d in line:
        shape=section(q,reach(s)); n=len(shape)
        for y,z in (inset(shape,d) if d else shape): v.append((s,FRONT+float(y),float(z)))
    f=[tuple(range(n)),tuple(range((len(line)-1)*n,len(line)*n))]+[(i*n+j,i*n+(j+1)%n,(i+1)*n+(j+1)%n,(i+1)*n+j) for i in range(len(line)-1) for j in range(n)]
    ob=mesh(name,v,f,plastic); consistent(ob)
    # Lower towards the outside, and a little further out at its lip
    for p_ in ob.data.vertices:
        z=p_.co.z; p_.co.z=z-q['fall']*p_.co.x*side; p_.co.x+=x+side*q['lean']*(5-z)/16
    ob.data.update(); polished(ob,40)
    # A sharp edge round each side face, so that face shades flat
    last=(len(line)-1)*n
    for edge in ob.data.edges:
        a,b=edge.vertices
        if max(a,b)<n or min(a,b)>=last: edge.use_edge_sharp=True
    return ob
for prefix,side in [('L',-1),('R',1)]:
    for num in ('1','2'):
        name,q=prefix+num,PADDLE[num]; w=2*M['L%s_R'%num]-.3; x=side*M['L%s_X'%num]
        paddle(name,side,x,w,q)
        # Its name, read from the top edge (the back), laid on the curve
        back=smooth(q['back'],20.1); ys=np.linspace(17,27,300); zs=back(ys); at_=lambda z: float(np.interp(-z,-zs,ys))
        mid=q['mid']; turn=math.atan2(at_(mid-.5)-at_(mid+.5),1.0)
        ob=text(name+' marking',name,4.6,(0,0,0),sunk,(0,0,0))
        for v in ob.data.vertices:
            z=mid-v.co.y*math.cos(turn); u=v.co.x
            v.co=(x+u+side*q['lean']*(5-z)/16,FRONT+at_(z)+.06,z-q['fall']*u*side)
        consistent(ob)
        if sum(poly.normal.y*poly.area for poly in ob.data.polygons)<0: ob.data.flip_normals()

# ---- The back -----------------------------------------------------------------------------
BACK=FRONT+THIN
# The label's place: a fine groove round it, one lower corner cut, in the
# shell's own plastic (faint on the real one too). Blank here
px0,pz0,pz1,c=32.0,42.2,67.0,3.6
cut(body,ribbon('Label groove',[(-px0+c,pz0),(px0,pz0),(px0,pz1),(-px0,pz1),(-px0,pz0+c)],.25,BACK-.2,BACK+1,shell,True))
# Six screws: four in the thin part, two deep in the grips' bottom ends
for x,z in [(-35.4,68.6),(35.4,68.6),(-35.4,16.1),(35.4,16.1),(-35.9,-67.1),(35.9,-67.1)]:
    low=z<0; y=FRONT+(16.5 if low else THIN-1.0)
    cut(body,cylinder('Screw well',2.5 if low else 2.15,24,(x,y+12,z),shell,bevel=0))
    cylinder('Screw',1.85,.6,(x,y+.3,z),screw,bevel=.15)
    for t in (0,90):
        bar=rounded('Screw cross',2.0,.42,.1,.1,(0,0,0),black); bar.rotation_euler=(0,math.radians(t),0); bar.location=(x,y+.62,z)

if CLEAR:
    inside=material('Board inside','16191a',0,.6); cell=material('Battery inside','1c1d20',0,.6); stripe=material('Battery stripes','74767a',0,.6)
    pads=material('Key pads inside','74767a',0,.7)
    rounded('Board',W-7,H-6,1.4,7,(0,FRONT+9.3,0),inside)
    BX,BZ0,BZ1,BY=37.0,-60.5,-21.0,FRONT+17.0
    rounded('Battery',2*BX,BZ1-BZ0,5.0,1,(0,BY-2.5,(BZ0+BZ1)/2),cell,.4)
    # Its wrapping's slanted stripes
    k=.55; verts=[]; faces=[]
    for s in np.arange(BZ0-2*BX*k,BZ1,1.8):
        # z = s + k (x + BX), cut to the battery's back
        line=[]
        for z0 in (s,s+.9):
            xs=[max(-BX,(BZ0-z0)/k-BX),min(BX,(BZ1-z0)/k-BX)]; line.append([(q,z0+k*(q+BX)) for q in xs] if xs[0]<xs[1]-.2 else None)
        if None in line: continue
        i=len(verts); verts+=[(q,BY+.03,z) for q,z in (line[0][0],line[0][1],line[1][1],line[1][0])]; faces.append((i,i+1,i+2,i+3))
    wrap=mesh('Battery stripes',verts,faces,stripe)
    if sum(q.normal.y*q.area for q in wrap.data.polygons)<0: wrap.data.flip_normals()
    # The rubber pads under the d-pad and A B X Y, with four posts round each
    for s in (-1,1):
        cylinder('Key pad',12.2,.5,(s*26.6,FRONT+3.2,-27.2),pads,bevel=0)
        for a in (-1,1):
            for b in (-1,1):
                px_,pz=s*26.6+a*8.1,-27.2+b*8.1
                cylinder('Key pad post',2.7,.8,(px_,FRONT+2.8,pz),pads,bevel=0); cylinder('Key pad hole',1.7,.1,(px_,FRONT+2.37,pz),cell,bevel=0)
    for s in (-1,1): rounded('Port shell',8.6,6.6,3.0,.4,(s*10.9,FRONT+5.6,-H/2+5.0),silver,.2)

# ---- The bottom edge --------------------------------------------------------------------------
# A USB-C port either side of the headphones' jack, and further out a dot and
# two slots on each side. The small words at the ports could not be read
LOW=-H/2
def bottompiece(name,w,h,depth,r,x,y,mat,z):
    ob=rounded(name,w,h,depth,r,(0,0,0),mat,min(.08,depth/3))
    ob.rotation_euler=(math.pi/2,0,0); ob.location=(x,y,z)
    return ob
UY,JY,USB_X=FRONT+5.6,FRONT+6.1,10.9
for s in (-1,1):
    x=s*USB_X
    cut(body,bottompiece('USB-C cutter',9.0,3.4,3,1.6,x,UY,None,LOW))
    usb=bottompiece('USB-C rim',9.3,3.7,.22,1.75,x,UY,silver,LOW+.02)
    cut(usb,bottompiece('USB-C rim hole',8.6,3.0,1,1.45,x,UY,None,LOW))
    bottompiece('USB-C interior',8.8,3.1,.1,1.5,x,UY,black,LOW+1.2)
    bottompiece('USB-C tongue',6.6,.7,.2,.2,x,UY,tongue,LOW+.6)
    cut(body,cylinder('Dot',.55,1.6,(s*18.4,JY,LOW),black,'Z',0))
    for a in (22.0,27.4): cut(body,bottompiece('Slot cutter',4.2,1.1,1.6,.5,s*a,JY,black,LOW))
cut(body,cylinder('Jack cutout',1.95,3,(0,JY,LOW),None,'Z',0))
jack=cylinder('Jack rim',2.7,.3,(0,JY,LOW-.02),tongue,'Z',.08)
cut(jack,cylinder('Jack rim hole',1.9,1,(0,JY,LOW),None,'Z',0))
cylinder('Jack interior',1.9,.1,(0,JY,LOW+1.3),black,'Z',0)

polished(body)

for ob in objects:
    if ob.type=='MESH': normals(ob)

root=bpy.data.objects.new('R36MAX',None); scene.collection.objects.link(root)
for ob in objects: ob.parent=root
# The Pixel 2's studio, unchanged, so the posters match
scene.render.engine='CYCLES'; scene.cycles.samples=32
scene.cycles.use_denoising=True
scene.render.image_settings.file_format='PNG'
scene.render.film_transparent=False
# A real studio around the product, for its reflections: Blender's own
# studio light (Poly Haven's studio_small_01, CC0), the same one the web page
# lights the 3D model with (design/handhelds/models/studio.hdr)
scene.world.use_nodes=True
world_nodes=scene.world.node_tree.nodes; world_nodes.clear()
studio_image=world_nodes.new('ShaderNodeTexEnvironment')
studio_image.image=bpy.data.images.load(str(Path(bpy.utils.system_resource('DATAFILES'))/'studiolights/world/studio.exr'))
background=world_nodes.new('ShaderNodeBackground'); background.inputs[1].default_value=STUDIO
world_out=world_nodes.new('ShaderNodeOutputWorld')
scene.world.node_tree.links.new(studio_image.outputs['Color'],background.inputs['Color'])
scene.world.node_tree.links.new(background.outputs[0],world_out.inputs['Surface'])
scene.view_settings.view_transform='AgX'
scene.view_settings.look='AgX - Medium High Contrast'

def area(name,loc,power,size,scale=1):
    data=bpy.data.lights.new(name,'AREA'); data.energy=power; data.shape='RECTANGLE'; data.size=size; data.size_y=size*scale
    ob=bpy.data.objects.new(name,data); scene.collection.objects.link(ob); ob.location=loc
    ob.rotation_euler=(Vector((0,0,0))-ob.location).to_track_quat('-Z','Y').to_euler()
    return ob
area('Large softbox',(-80,-100,110),220000,90,1.5)
area('Right strip',(85,-35,35),160000,20,5)
area('Rear rim',(30,70,90),240000,65,1.5)
area('Front fill',(0,-110,-40),55000,70)
# Behind the camera: what a satin metal face mirrors back at the viewer
area('Front softbox',(0,-300,25),float(os.environ.get('FRONT','400000')),700,.45)
camdata=bpy.data.cameras.new('Review camera'); camera=bpy.data.objects.new('Review camera',camdata); scene.collection.objects.link(camera); scene.camera=camera
camdata.type='ORTHO'; camdata.ortho_scale=165
camera.location=(0,-220,0); camera.rotation_euler=(Vector((0,0,0))-camera.location).to_track_quat('-Z','Y').to_euler()
bpy.ops.wm.save_as_mainfile(filepath=str(OUT/'r36max.blend'))
# The deployment geometry as material primitives, the screen apart
bpy.ops.object.select_all(action='DESELECT')
for ob in objects:
    if ob != screen: ob.select_set(True)
bpy.context.view_layer.objects.active=body
bpy.ops.object.join()
body.name='Housing and controls'
bpy.ops.object.select_all(action='DESELECT')
root.select_set(True); body.select_set(True); screen.select_set(True)
root.scale=(.001,)*3
(ROOT/'design/handhelds/models').mkdir(parents=True,exist_ok=True)
bpy.ops.export_scene.gltf(filepath=str(ROOT/'design/handhelds/models/r36max.glb'),export_format='GLB',use_selection=True,export_apply=True,export_yup=True,export_cameras=False,export_lights=False)
root.scale=(1,1,1)
# The site's camera (site/pixel2.js), for the poster and the music picture:
# in perspective, EYE_LONG times the handheld's longest side from the middle
# of what the GLB holds (the page turns it about that middle), seeing `frame`
# mm across the picture's longer side there, so the poster is the page's
# first frame of the model (DESIGN.md 11.10)
EYE_LONG=3.7
def perspective(frame):
    turn=root.rotation_euler.copy(); root.rotation_euler=(0,0,0); bpy.context.view_layer.update()
    corners=[ob.matrix_world@Vector(c) for ob in (body,screen) for c in ob.bound_box]
    lo=Vector([min(c[i] for c in corners) for i in range(3)]); hi=Vector([max(c[i] for c in corners) for i in range(3)])
    middle=root.matrix_world.inverted()@((lo+hi)/2); eye=EYE_LONG*max(hi.x-lo.x,hi.z-lo.z)
    root.rotation_euler=turn; bpy.context.view_layer.update()
    middle=root.matrix_world@middle
    camdata.type='PERSP'; camdata.sensor_fit='AUTO'; camdata.angle=2*math.atan(frame/2/eye)
    camdata.clip_start=eye/10; camdata.clip_end=eye*3
    camera.location=middle+Vector((0,-eye,0))
    camera.rotation_euler=(middle-camera.location).to_track_quat('-Z','Y').to_euler()
if '--render' in sys.argv:
    inspection=area('Inspection fill',(0,-100,0),65000,90)
    for name,loc in [('front',(0,-220,0)),('back',(0,220,0)),('left',(-220,0,0)),('right',(220,0,0)),('top',(0,0,220)),('bottom',(0,0,-220))]:
        camera.location=loc
        inspection.location=Vector(loc).normalized()*110
        inspection.rotation_euler=(-inspection.location).to_track_quat('-Z','Y').to_euler()
        camera.rotation_euler=(Vector((0,0,0))-camera.location).to_track_quat('-Z','Y').to_euler()
        if name in ('left','right'):
            scene.render.resolution_x=400; scene.render.resolution_y=1100; camdata.ortho_scale=165
        elif name in ('top','bottom'):
            scene.render.resolution_x=1000; scene.render.resolution_y=500; camdata.ortho_scale=115
            camera.rotation_euler=(0,0,0) if name=='top' else (math.pi,0,0)
        else:
            scene.render.resolution_x=800; scene.render.resolution_y=1100; camdata.ortho_scale=165
        scene.render.filepath=str(OUT/(name+'.png'))
        bpy.ops.render.render(write_still=True)
    inspection.hide_render=True
    # The Pixel 2 poster's pose and scale: 8.807 px a millimetre, so 1420 px
    # is 161.2 mm, room for its 149
    root.rotation_euler=(Matrix.Rotation(-.28,4,'Z')).to_euler()
    perspective(1420*109/960)
    scene.render.resolution_x=880; scene.render.resolution_y=1420
    scene.render.film_transparent=True
    SCREENS=next(p for p in (ROOT/'res/readme/r36max',ROOT/'res/readme/r36splus') if (p/'systems.png').is_file())
    picture=os.environ.get('R36MAX_SCREEN', str(SCREENS/'systems.png'))
    nodes=display.node_tree.nodes; nodes.clear()
    image=nodes.new('ShaderNodeTexImage'); image.image=bpy.data.images.load(picture)
    emission=nodes.new('ShaderNodeEmission'); output=nodes.new('ShaderNodeOutputMaterial')
    display.node_tree.links.new(image.outputs['Color'],emission.inputs['Color'])
    display.node_tree.links.new(emission.outputs[0],output.inputs['Surface'])
    scene.render.filepath=str(OUT/'hero.png')
    bpy.ops.render.render(write_still=True)
    def plain(path):
        """The PNG without its text blocks: Cycles writes how long it drew there"""
        data=path.read_bytes(); kept=data[:8]; at=8
        while at<len(data):
            size=int.from_bytes(data[at:at+4],'big')+12
            if data[at+4:at+8]!=b'tEXt': kept+=data[at:at+size]
            at+=size
        path.write_bytes(kept)
    # The poster as WebP, a twentieth of a PNG's bytes: its alpha lossless,
    # its colours at quality 90. The thumbnail and the music picture stay PNG
    settings=scene.render.image_settings; was=(settings.file_format,settings.color_mode,settings.quality)
    settings.file_format='WEBP'; settings.color_mode='RGBA'; settings.quality=90
    bpy.data.images['Render Result'].save_render(str(ROOT/'design/handhelds/models/r36max-poster.webp'))
    settings.file_format,settings.color_mode,settings.quality=was
    thumb=bpy.data.images.load(str(OUT/'hero.png'))
    thumb.scale(thumb.size[0]//4,thumb.size[1]//4)
    thumb.filepath_raw=str(ROOT/'design/handhelds/models/r36max-thumb.png'); thumb.file_format='PNG'; thumb.save()
    plain(ROOT/'design/handhelds/models/r36max-thumb.png')
    # The music section's picture, as the Pixel 2's: the same pose and
    # scale, its own Now Playing in the Cassette look
    # (nowplaying-cassette.png of the same screens) on the screen
    image.image=bpy.data.images.load(str(SCREENS/'nowplaying-cassette.png'))
    scene.render.filepath=str(OUT/'music.png')
    bpy.ops.render.render(write_still=True)
    bpy.data.images['Render Result'].save_render(str(ROOT/'design/handhelds/models/r36max-music.png'))
    plain(ROOT/'design/handhelds/models/r36max-music.png')
print('R36Max asset:',ROOT/'design/handhelds/models/r36max.glb')
