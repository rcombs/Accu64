#!/usr/bin/env python3
"""Integer references for combiner rounding and nine-bit intermediate values."""
import argparse
from functools import lru_cache
from itertools import product
from pathlib import Path
OUTPUT=Path(__file__).resolve().parents[1]/'src/rdp/rdp_precision_vectors.inc'
FIELDS=('mode','b0','d0','stage1','b1','d1','prim','env','raw0r','raw0g','raw0b','raw1r','raw1g','raw1b','alpha0','reserved')
VALUES=(0,1,2,3,7,15,31,63,64,95,127,128,129,191,254,255)
TARGETS=(-254,-193,-192,-130,-129,-128,-127,-2,-1,0,1,2,126,127,128,129,130,254,255,256,257,258,382,383,384,385,386,509,510,511)
ALPHA_TARGETS=(-255,)+TARGETS


def signed9(value):
    return ((value+256)&511)-256


def expand(value):
    return signed9(value-128)+128


def equation(a,b,c,d):
    return ((expand(a)-expand(b))*signed9(c)+128)//256+expand(d)


def clamp(value):
    return max(0,min(255,expand(value)))


def source(which,a,b):
    return (b,a,256,0)[which&3]


@lru_cache(None)
def templates(alpha=False):
    found={}
    targets=ALPHA_TARGETS if alpha else TARGETS
    subtractors=range(4) if alpha else (0,1,3)
    palette=(0,1,2,63,64,126,127,128,129,130,191,192,193,253,254,255)
    for a,b,c,dsel,bsel,one in product(palette,palette,VALUES,range(4),subtractors,(False,True)):
        if alpha:c=b
        value=equation(256 if one else a,source(bsel,a,b),c,(0,a,b,256)[dsel])
        if value in targets and value not in found:found[value]=(a,b,c,dsel,bsel|(256 if one else 0))
        if len(found)==len(targets):return found
    # Exact boundary coverage can need an input between the coarse anchors.
    for a,b,dsel,bsel,one in product(range(256),range(256),range(4),subtractors,(False,True)):
        c=b
        value=equation(256 if one else a,source(bsel,a,b),c,(0,a,b,256)[dsel])
        if value in targets and value not in found:found[value]=(a,b,c,dsel,bsel|(256 if one else 0))
        if len(found)==len(targets):return found
    raise AssertionError(('Missing exact precision boundaries',set(targets)-found.keys()))


def make(mode,b0,d0,stage1,b1,d1,a,b,c,c1):
    # Nonuniform channels expose channel routing while R lands on a hand-picked
    # scalar boundary. Alpha supplies the independent first/second coefficient.
    ar=(a,(a+73)&255,a^0x55);br=(b,b^0xa6,(b+101)&255)
    alpha0=equation(256 if b0&256 else a,source(b0,a,b),b,(0,a,b,256)[d0]) if mode==2 else 256
    raw0=[];raw1=[]
    for av,bv in zip(ar,br):
        value=equation(256 if b0&256 else av,source(b0,av,bv),c,(0,av,bv,256)[d0])
        raw0.append(0 if mode==2 else value)
        if mode==2:final=equation(av,bv,alpha0,bv)
        elif not mode or not stage1:final=value
        elif stage1==1:final=equation(value,source(b1,av,bv),c1,(0,av,bv,256)[d1])
        elif stage1==2:final=equation(av,value,c1,(0,av,bv,256)[d1])
        elif stage1==3:final=equation(av,bv,value,(0,av,bv,256)[d1])
        elif stage1==4:final=equation(av,bv,c1,value)
        else:raise AssertionError(stage1)
        raw1.append(final)
    prim=sum(v<<s for v,s in zip(ar+(a if mode==2 else c,),(24,16,8,0)))
    env=sum(v<<s for v,s in zip(br+(b if mode==2 else c1,),(24,16,8,0)))
    c=dict(zip(FIELDS,(mode,b0,d0,stage1,b1,d1,prim,env,*raw0,*raw1,alpha0,0)))
    rgba=sum(v<<s for v,s in zip(tuple(map(clamp,raw1))+(255,),(24,16,8,0)))
    return c,rgba


def collections():
    anchors=(0,1,2,63,64,127,128,129,191,253,254,255)
    rounding=[make(0,0,2,0,0,0,anchors[j],anchors[(j+5)%12],c,0)
              for c in VALUES for j in range(12)]
    out=[('rcp_rounding',rounding)]
    for mode,stage,name in ((0,0,'clamping'),(1,1,'combined_a'),(1,2,'combined_b'),
                            (1,3,'combined_c'),(1,4,'combined_d'),(2,0,'combined_alpha')):
        data=[];basis=templates(mode==2);targets=ALPHA_TARGETS if mode==2 else TARGETS
        for i in range(192):
            a,b,c,d0,b0=basis[targets[i%len(targets)]]
            data.append(make(mode,b0,d0,stage,(0,1,3)[i%3],(i//4)%4,a,b,c,(0,1,64,128,254,255)[(i//len(targets))%6]))
        out.append(('rcp_'+name,data))
    return out


def render():
    out=['/* Generated original MIT integer references: tools/generate_rdp_combiner_precision.py.',
         ' * N64 Programming Manual12.6; SGI RDP Command Summary Set Combine Mode table19. */']
    for name,cases in collections():
        out.append(f'static const struct rcp_vector {name}[] = {{')
        for c,rgba in cases:
            out.append('    {'+', '.join(f'0x{c[k]:08x}u' if k in ('prim','env') else str(c[k]) for k in FIELDS)+',')
            out.append('     {'+', '.join(f'0x{rgba:08x}u' for _ in range(16))+'}},')
        out.append('};')
    return '\n'.join(out)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--check',action='store_true');args=p.parse_args()
    if args.check:
        if OUTPUT.read_text()!=render():raise SystemExit('Precision fixture differs; regenerate')
    else:OUTPUT.write_text(render())


if __name__=='__main__':main()
