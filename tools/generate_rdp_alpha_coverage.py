#!/usr/bin/env python3
"""Independent subpixel, coverage, alpha and controlled-blender references."""
import argparse
from itertools import product
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]/'src/rdp'
FIELDS=('kind','mode','shape','shade','parameter','depth','som','prim','env','fog','blend','memory','alpha_expected','cvg_expected','expected0','expected1')
AA=8;IR=64;COLOR=128;TIMES=4096;SELECT=8192;FORCE=16384;COMPARE=1;ZPRIM=4
TWO=1;SHADED=2;PAIR=4;UNIFORM=8
SAMPLES=((0,0),(2,0),(1,1),(3,1),(0,2),(2,2),(1,3),(3,3))
ALPHAS=(0,1,15,16,31,32,63,64,127,128,191,224,254,255)
FACTORS=(0,1,7,8,15,16,31,32,63,64,127,128,191,224,254,255)


def shape(left,right,top,bottom,dl=0,dr=0):
    mask=[top<=y<bottom and left+dl*y<=x<right+dr*y for x,y in SAMPLES]
    return (left,right,dl,dr,top,bottom,sum(mask),int(mask[0]))


SHAPES=[shape(l,r,t,b) for l in range(4) for r in range(l+1,5)
        for t in range(4) for b in range(t+1,5)]
SHAPES += [shape(1,4,0,4,-1,0),shape(0,6,0,4,0,-1)]
FULL=next(i for i,s in enumerate(SHAPES) if s[6]==8)
ONE=next(i for i,s in enumerate(SHAPES) if s[6]==1)
_representatives={}
for i,s in enumerate(SHAPES):_representatives.setdefault(s[6:],i)
REPRESENTATIVES=tuple(_representatives[k] for k in sorted(_representatives))
assert len(SHAPES)==102 and len(REPRESENTATIVES)==16


def rgb(v):return tuple((v>>s)&255 for s in (24,16,8))

def color(v,a):return sum(c<<s for c,s in zip(tuple(v)+(a,),(24,16,8,0)))

def mux(cycle,p,a,m,b):
    return p<<(30-2*cycle)|a<<(26-2*cycle)|m<<(22-2*cycle)|b<<(18-2*cycle)


def modes(*,aa=True,ir=True,force=True,dest=2,first=(0,1,0,2),second=None,
          times=False,select=False,compare=False,on_coverage=False,zprim=False):
    if second is None:second=first
    return (AA if aa else 0)|(IR if ir else 0)|(FORCE if force else 0)|(dest<<8)|\
        (TIMES if times else 0)|(SELECT if select else 0)|(COMPARE if compare else 0)|\
        (COLOR if on_coverage else 0)|(ZPRIM if zprim else 0)|mux(0,*first)|mux(1,*second)


def alpha_coverage(alpha,cvg,som):
    a=256 if alpha==255 else alpha
    product=(a*cvg+4)//8
    count=product//32 if som&TIMES else cvg
    if som&SELECT:a=product if som&TIMES else cvg*32
    return min(255,a),count


def stored_coverage(destination,blending,count,memory):
    if destination==0:
        value=count+memory if blending else count-1
        return 7 if value&8 else value&7
    if destination==1:return (count+memory)&7
    if destination==2:return 7
    return memory


def blend(v,pixel,alpha,cycle,final,enabled,overflow,memcvg):
    som=v['som'];p=(som>>(30-2*cycle))&3;a=(som>>(26-2*cycle))&3
    m=(som>>(22-2*cycle))&3;b=(som>>(18-2*cycle))&3
    if not som&IR:assert p!=1 and m!=1
    colors=(pixel,rgb(v['memory']),rgb(v['blend']),rgb(v['fog']))
    if final and som&COLOR and not overflow:return colors[m]
    if final and (not enabled or (a==0 and b==0 and alpha==255)):return colors[p]
    aa=(alpha,v['fog']&255,v['shade'],0)[a]
    bb=((255-aa),memcvg*32,255,0)[b]
    aa//=8;bb//=8
    if b==1:
        assert som&ZPRIM and not v['mode']&TWO
        exponent=v['depth'].bit_length()-1
        shift=4 if exponent<11 else 15-exponent
        aa &= 0x3c;bb=(bb>>shift)|3
    result=[]
    for x,y in zip(colors[p],colors[m]):
        n=x*aa+y*(bb+1)
        if not final or som&FORCE:out=n//32
        elif not n:out=0
        else:
            divisor=4*((aa>>2)+(bb>>2)+1)
            assert divisor&(divisor-1)==0,('Non-power-of-two divider outside this fixture',divisor)
            out=n//divisor
        result.append(out&255)
    return tuple(result)


def vector(kind,parameter,**kwargs):
    v=dict.fromkeys(FIELDS,0)
    v.update(kind=kind,parameter=parameter,shape=FULL,shade=173,som=modes(),
             prim=255,env=0,fog=0x29e749ff,blend=0xac0b5900,memory=0x7195cb00)
    v.update(kwargs)
    cvg,cvbit=SHAPES[v['shape']][6:]
    final_alpha=(v['env'] if kind==10 else v['prim'])&255
    alpha,count=alpha_coverage(final_alpha,cvg,v['som'])
    comparison=(v['prim']&255) if kind==10 else alpha
    v['alpha_expected']=comparison;v['cvg_expected']=count
    if v['mode']&PAIR:v['blend']=(v['blend']&0xffffff00)|comparison
    memory=(v['memory']>>5)&7 if v['som']&IR else 7
    overflow=bool((memory+count)&8)
    blending=bool(v['som']&FORCE or v['som']&AA and not overflow)
    admission=bool(count) if v['som']&AA else bool(cvbit)
    pixel=rgb(v['prim'])
    if v['mode']&TWO:pixel=blend(v,pixel,alpha,0,False,blending,overflow,memory)
    pixel=blend(v,pixel,alpha,1 if v['mode']&TWO else 0,True,blending,overflow,memory)
    coverage=stored_coverage((v['som']>>8)&3,blending,count,memory)
    for half in (0,1):
        threshold=min(255,comparison+half) if v['mode']&PAIR else v['blend']&255
        write=admission and (not v['som']&COMPARE or comparison>=threshold)
        v[f'expected{half}']=color(pixel,coverage<<5) if write else v['memory']
    return v


def coverage_groups():
    out=[('raa_geometry',[vector(0,i*2+a,shape=i,som=modes(aa=bool(a),dest=1))
                         for i in range(102) for a in range(2)])]
    # AA-off still admits the original top-left sample after alpha reduces
    # coverage to zero. In nonblended CLAMP, coverage-1 then wraps to seven.
    for dest,mem in product(range(4),range(8)):
        out[0][1].append(vector(0,len(out[0][1]),mode=PAIR,prim=0,memory=0x7195cb00|(mem<<5),
            som=modes(aa=False,force=False,dest=dest,times=True,compare=True)))
    for dest in range(4):
        data=[]
        for s,mem,ir in product(REPRESENTATIVES,range(8),(False,True)):
            data.append(vector(1,len(data),shape=s,memory=0x7195cb00|(mem<<5),som=modes(ir=ir,dest=dest)))
        out.append((f'raa_store_{dest}',data))
    data=[]
    for s,mem,aa in product(REPRESENTATIVES,range(8),(False,True)):
        data.append(vector(2,len(data),shape=s,memory=0x7195cb00|(mem<<5),som=modes(aa=aa,force=False,dest=0)))
    out.append(('raa_automatic',data))
    for aa in (True,False):
        for control in range(4):
            data=[]
            for s,a in product(REPRESENTATIVES,ALPHAS):
                data.append(vector(3,len(data),shape=s,prim=a,mode=PAIR,
                    som=modes(aa=aa,dest=1,times=bool(control&1),select=bool(control&2),compare=True)))
            out.append((f'raa_alpha_{int(aa)}_{control}',data))
    data=[]
    for s,mem,on in product(REPRESENTATIVES,range(8),(False,True)):
        data.append(vector(4,len(data),shape=s,memory=0x7195cb00|(mem<<5),
            som=modes(dest=1,first=(0,1,1,3),on_coverage=on)))
    out.append(('raa_color_on_coverage',data))
    assert [len(v) for _,v in out]==[236]+[256]*5+[224]*8+[256]
    return out


def numeric_groups():
    data=[vector(5,a,prim=0xd5259500|(a^0xa5),fog=0x29e74900|a,
                 som=modes(first=(0,1,1,0))) for a in range(256)]
    out=[('rab_fog_alpha',data)]
    data=[]
    for p,m,a,b in product(range(4),range(4),(0,64,128,255),(0,2,3)):
        data.append(vector(6,len(data),prim=0xd525956d,fog=0x29e74900|a,
                           som=modes(first=(p,1,m,b))))
    out.append(('rab_rgb_sources',data))
    data=[]
    for selector,b,a in product(range(4),(0,2,3),FACTORS):
        alphas=[a^0xa5,(a+73)&255,a^0x55]
        if selector<3:alphas[selector]=a
        data.append(vector(7,len(data),mode=SHADED,prim=0xd5259500|alphas[0],
             fog=0x29e74900|alphas[1],shade=alphas[2],som=modes(first=(0,selector,1,b))))
    out.append(('rab_alpha_sources',data))
    for batch,encodings in enumerate(((0,12),(14,15))):
        data=[]
        for enc,mem,a in product(encodings,range(8),FACTORS):
            data.append(vector(8,len(data),depth=1<<enc,memory=0x7195cb00|(mem<<5),
                prim=0xd5259500|(a^0xa5),fog=0x29e74900|a,som=modes(first=(0,1,1,1),zprim=True)))
        out.append((f'rab_memory_alpha_{batch}',data))
    data=[]
    for p,m,a,b in product(range(4),range(4),(0,64,128,255),(0,2,3)):
        data.append(vector(9,len(data),mode=TWO|UNIFORM,prim=0xd525956d,fog=0x29e74900|a,
            som=modes(first=(0,1,1,0),second=(p,1,m,b))))
    out.append(('rab_two_cycle',data))
    data=[vector(10,a,mode=TWO|PAIR,prim=a,env=a^0xa5,som=modes(compare=True)) for a in range(256)]
    out.append(('rab_compare_two',data))
    data=[]
    pairs=(((0,1,255),(255,127,0)),((16,128,240),(240,32,96)),((213,37,149),(113,149,203)),
           ((1,3,7),(254,128,64)),((63,127,191),(192,64,128)),((255,255,255),(0,1,2)))
    for a5,low,pair in product((3,7,15,31),range(8),pairs):
        p,m=pair;a=a5*8+low
        data.append(vector(11,len(data),shape=ONE,prim=color(p,109),fog=0x29e74900|a,
            memory=color(m,0),som=modes(force=False,dest=1,first=(0,1,1,3))))
    out.append(('rab_normalization',data))
    data=[vector(12,a,mode=PAIR,prim=a,som=modes(compare=True)) for a in range(256)]
    out.append(('rab_compare_one',data))
    assert [len(v) for _,v in out]==[256,192,192,256,256,192,256,192,256]
    return out


def render():
    shapes=['/* Original quarter-pixel geometries and eight-sample counts. */',
            'static const struct rda_shape rda_shapes[] = {']
    shapes += ['    {'+', '.join(map(str,s))+'},' for s in SHAPES]
    shapes.append('};')
    outputs={'rdp_alpha_shapes.inc':'\n'.join(shapes)+'\n'}
    for filename,groups in (('rdp_alpha_vectors.inc',coverage_groups()),('rdp_blender_vectors.inc',numeric_groups())):
        out=['/* Generated original MIT references: tools/generate_rdp_alpha_coverage.py.',
             ' * N64 Programming Manual15.2/15.3/15.5; SGI RDP Command Summary tables12/13/19/20. */']
        for name,cases in groups:
            out.append(f'static const struct rda_vector {name}[] = {{')
            for v in cases:
                out.append('    {'+', '.join(f'0x{v[k]:08x}u' if k in ('som','prim','env','fog','blend','memory','expected0','expected1') else str(v[k]) for k in FIELDS)+'},')
            out.append('};')
        outputs[filename]='\n'.join(out)+'\n'
    return outputs


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--check',action='store_true');a=p.parse_args()
    for name,text in render().items():
        if a.check:
            if (ROOT/name).read_text()!=text:raise SystemExit('Reference differs: '+name)
        else:(ROOT/name).write_text(text)


if __name__=='__main__':main()
