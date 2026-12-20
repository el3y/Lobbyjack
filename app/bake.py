#!/usr/bin/env python3
"""Draws the program's letters and icons into assets/art.bin. Text is Inter (SIL Open Font License 1.1).
SPDX-License-Identifier: GPL-3.0-or-later"""
import struct, os, math
from PIL import Image, ImageDraw, ImageFont
D='/usr/share/fonts/opentype/inter/'; here=os.path.dirname(os.path.abspath(__file__))
fonts=[('Inter-Regular',25),('Inter-Regular',29),('Inter-SemiBold',29),('Inter-SemiBold',38),('Inter-Light',42)]
head=b''; data=b''; base=8+len(fonts)*(8+224*12)+4
icons=[]
def icon(f,s=40,k=8):
    im=Image.new('L',(s*k,s*k)); d=ImageDraw.Draw(im); f(d,s*k/24); icons.append(im.resize((s,s),Image.LANCZOS))
P=lambda u,*p:[(x*u,y*u) for x,y in p]
def pad(d,u): d.rounded_rectangle([2*u,7*u,22*u,16*u],4.500*u,fill=255); d.ellipse([1.500*u,9*u,9*u,19*u],fill=255); d.ellipse([15*u,9*u,22.500*u,19*u],fill=255); d.ellipse([7.500*u,15.500*u,16.500*u,21*u],fill=0); d.rectangle([5.300*u,10.600*u,9.300*u,11.900*u],fill=0); d.rectangle([6.650*u,9.250*u,7.950*u,13.250*u],fill=0); d.ellipse([15.200*u,9.800*u,17.400*u,12*u],fill=0); d.ellipse([17*u,11.600*u,19.200*u,13.800*u],fill=0)
def ppl(d,u): d.ellipse([5.400*u,4.400*u,12.600*u,11.600*u],fill=255); d.pieslice([2*u,13.500*u,16*u,28*u],180,360,fill=255); d.ellipse([14.400*u,6.200*u,20*u,11.800*u],fill=255); d.pieslice([13*u,13.800*u,23*u,27*u],270,360,fill=255); d.rectangle([0,20.500*u,24*u,24*u],fill=0)
def chip(d,u):
    d.rounded_rectangle([5*u,5*u,19*u,19*u],2*u,fill=255); d.rectangle([9*u,9*u,15*u,15*u],fill=0)
    for q in (7,11.200,15.400):
        for a in ((q,2,q+1.700,5),(q,19,q+1.700,22),(2,q,5,q+1.700),(19,q,22,q+1.700)): d.rectangle([v*u for v in a],fill=255)
def home(d,u): d.polygon(P(u,(12,3),(22,12),(2,12)),fill=255); d.rectangle([5*u,11*u,19*u,20.500*u],fill=255); d.rectangle([10*u,14.500*u,14*u,21*u],fill=0)
def disc(d,u): d.ellipse([2.500*u,2.500*u,21.500*u,21.500*u],fill=255); d.ellipse([8.300*u,8.300*u,15.700*u,15.700*u],fill=0); d.ellipse([10.300*u,10.300*u,13.700*u,13.700*u],fill=255)
def cog(d,u):
    for y,x in ((6,15),(12,8),(18,14)): d.rounded_rectangle([3*u,(y-1)*u,21*u,(y+1)*u],u,fill=255); d.ellipse([(x-3)*u,(y-3)*u,(x+3)*u,(y+3)*u],fill=255); d.ellipse([(x-1.200)*u,(y-1.200)*u,(x+1.200)*u,(y+1.200)*u],fill=0)
def heart(d,u): d.ellipse([2.500*u,4*u,12.600*u,14*u],fill=255); d.ellipse([11.400*u,4*u,21.500*u,14*u],fill=255); d.polygon(P(u,(3.600,11.800),(20.400,11.800),(12,21)),fill=255)
def warn(d,u): d.polygon(P(u,(12,2.500),(23,21.500),(1,21.500)),fill=255); d.rectangle([11*u,9*u,13*u,15*u],fill=0); d.rectangle([11*u,16.800*u,13*u,18.800*u],fill=0)
def lock(d,u): d.arc([7*u,3*u,17*u,15*u],180,360,fill=255,width=int(2.200*u)); d.rounded_rectangle([5*u,10*u,19*u,21*u],2*u,fill=255)
def cross(d,u): d.line(P(u,(6,6),(18,18)),fill=255,width=int(2.200*u)); d.line(P(u,(18,6),(6,18)),fill=255,width=int(2.200*u))
def circ(d,u): d.ellipse([5*u,5*u,19*u,19*u],outline=255,width=int(2.200*u))
def tri(d,u): d.polygon(P(u,(12,4.500),(20,18),(4,18)),outline=255,width=int(2.200*u))
def sq(d,u): d.rectangle([5.500*u,5.500*u,18.500*u,18.500*u],outline=255,width=int(2.200*u))
for f in (pad,ppl,chip,home,disc,cog,heart,warn,lock,cross,circ,tri,sq): icon(f)
for s in (56,120):
    u=s*8/40
    for shape in range(5):
        im=Image.new('L',(s*8,s*8)); d=ImageDraw.Draw(im)
        if shape==0: d.ellipse([10*u,10*u,30*u,30*u],fill=255)
        else: d.polygon(P(u,*[None,((20,8),(31,28),(9,28)),((20,7),(32,20),(20,33),(8,20)),((10,10),(30,10),(30,30),(10,30)),((20,7),(24,16),(33,17),(26,23),(28,33),(20,28),(12,33),(14,23),(7,17),(16,16))][shape]),fill=255)
        icons.append(im.resize((s,s),Image.LANCZOS))
def globe(d,u):
    w=int(1.900*u); d.ellipse([2.500*u,2.500*u,21.500*u,21.500*u],outline=255,width=w); d.ellipse([7.600*u,2.500*u,16.400*u,21.500*u],outline=255,width=w); d.rectangle([3*u,11*u,21*u,12.900*u],fill=255)
icon(globe)
# player icons, on a 40 by 40 grid
E=lambda d,u,a,b,c,e,v=255: d.ellipse([a*u,b*u,c*u,e*u],fill=v)
G=lambda d,u,v,*p: d.polygon(P(u,*p),fill=v)
def crown(d,u): G(d,u,255,(8,28),(7,13),(14.5,19),(20,9),(25.5,19),(33,13),(32,28)); d.rounded_rectangle([8*u,29.5*u,32*u,33*u],u,fill=255)
def bolt(d,u): G(d,u,255,(23,6),(10,22.5),(18.5,22.5),(16,34),(30,16.5),(21.5,16.5))
def ghost(d,u):
    E(d,u,9,7,31,29); d.rectangle([9*u,18*u,31*u,30*u],fill=255)
    for a in (9,16.33,23.66): E(d,u,a,26,a+7.34,34)
    E(d,u,13,15,18.4,22,0); E(d,u,21.6,15,27,22,0)
def skull(d,u):
    E(d,u,8,7,32,28); d.rounded_rectangle([13*u,23*u,27*u,33*u],2*u,fill=255); E(d,u,12,15,18.5,22,0); E(d,u,21.5,15,28,22,0); G(d,u,0,(20,21.5),(22,25),(18,25))
    for a in (16.6,19.5,22.4): d.rectangle([a*u,28*u,(a+1)*u,33.2*u],fill=0)
def moon(d,u): E(d,u,8,7,34,33); E(d,u,15.5,4,39,27.500,0)
def paw(d,u):
    for a,b in ((7,14),(13.2,7.500),(20.800,7.500),(27,14)): E(d,u,a,b,a+6,b+8)
    E(d,u,11.500,20,28.500,33)
def rocket(d,u): G(d,u,255,(20,5),(25.500,12),(26.500,21),(24,28),(16,28),(13.500,21),(14.500,12)); G(d,u,255,(13.500,19),(8,27),(8,31),(14.800,26.500)); G(d,u,255,(26.500,19),(32,27),(32,31),(25.200,26.500)); G(d,u,255,(17,29.500),(23,29.500),(20,36)); E(d,u,17,13,23,19,0)
def cat(d,u): E(d,u,8,12,32,33); G(d,u,255,(9,20),(8.500,6),(19,13)); G(d,u,255,(31,20),(31.500,6),(21,13)); E(d,u,13,19,17,24.500,0); E(d,u,23,19,27,24.500,0); G(d,u,0,(18.200,26),(21.800,26),(20,28.300))
def alien(d,u): E(d,u,8.500,6,31.500,26); G(d,u,255,(9,18),(31,18),(22.500,33.500),(17.500,33.500)); G(d,u,0,(12,16),(18.500,20),(18,24),(13.500,22)); G(d,u,0,(28,16),(21.500,20),(22,24),(26.500,22))
def dice(d,u):
    d.rounded_rectangle([8*u,8*u,32*u,32*u],4*u,fill=255)
    for a,b in ((14,14),(26,14),(20,20),(14,26),(26,26)): E(d,u,a-2,b-2,a+2,b+2,0)
def badge(f,s=120,k=8): im=Image.new('L',(s*k,s*k)); f(ImageDraw.Draw(im),s*k/40); icons.append(im.resize((s,s),Image.LANCZOS))
for f in (crown,bolt,ghost,skull,moon,paw,rocket,cat,alien,dice): badge(f)
def bigpad(d,u):
    g=Image.new('L',(int(24*u),int(24*u))); pad(ImageDraw.Draw(g),u); g=g.resize((int(30*u),int(30*u)),Image.LANCZOS); d.bitmap((5*u,5*u),g,fill=255)
badge(bigpad)
def opened(d,u): d.line(P(u,(5,9),(12,16),(19,9)),fill=255,width=int(2.600*u),joint="curve")
def shut(d,u): d.line(P(u,(9,5),(16,12),(9,19)),fill=255,width=int(2.600*u),joint="curve")
icon(opened); icon(shut)
# the logo: a lobby hub with three members jacked in. The top one, you, is drawn apart so it can have its own colour.
def logo(d,u,part):
    cx,cy=20*u,20.4*u; hub=4.7*u; ring=10.2*u; node=3.3*u; lw=int(2.9*u)
    ang=(-90,150,30) # top (you), lower-left, lower-right
    pts=[(cx+ring*math.cos(math.radians(a)),cy+ring*math.sin(math.radians(a))) for a in ang]
    if part==0:
        for px,py in pts: d.line([(cx,cy),(px,py)],fill=255,width=lw)
        d.ellipse([cx-hub,cy-hub,cx+hub,cy+hub],fill=255)
        for px,py in pts[1:]: d.ellipse([px-node,py-node,px+node,py+node],fill=255)
    else:
        px,py=pts[0]; d.ellipse([px-node,py-node,px+node,py+node],fill=255)
for part in (0,1): badge(lambda d,u,part=part: logo(d,u,part),64)
base+=len(icons)*8
for name,size in fonts:
    f=ImageFont.truetype(D+name+'.otf',size); asc,desc=f.getmetrics(); head+=struct.pack('<hhi',asc,asc+desc,0)
    for c in range(32,256):
        ch=chr(c); adv=round(f.getlength(ch)*64) if c<127 or c>160 else 0; w=h=x=y=0; off=base+len(data)
        if adv and ch!=' ':
            b=f.getbbox(ch)
            if b[2]>b[0] and b[3]>b[1]:
                x,y,w,h=b[0],b[1],b[2]-b[0],b[3]-b[1]; im=Image.new('L',(w,h)); ImageDraw.Draw(im).text((-x,-y),ch,font=f,fill=255); data+=im.tobytes()
        head+=struct.pack('<IBBbbHH',off,w,h,x,y,adv,0)
it=b''
for im in icons: it+=struct.pack('<IHH',base+len(data),*im.size); data+=im.tobytes()
out=b'LPA1'+struct.pack('<HH',len(fonts),len(icons))+head+struct.pack('<I',0)+it+data
assert len(out)-len(data)==base,(len(out)-len(data),base)
open(here+'/assets/art.bin','wb').write(out); print(len(out),'bytes,',len(icons),'icons')
# home screen icon: the Lobbyjack badge (plug + DualSense + wordmark)
Image.open(here+'/assets/logo.png').convert('RGB').resize((512,512),Image.LANCZOS).save(here+'/sce_sys/icon0.png')
