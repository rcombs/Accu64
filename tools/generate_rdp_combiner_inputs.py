#!/usr/bin/env python3
"""Original numeric references for programmable combiner and key inputs."""
import argparse
from pathlib import Path
OUTPUT=Path(__file__).resolve().parents[1]/'src/rdp/rdp_input_vectors.inc'
FIELDS=('kind','parameter','prim','env','fraction','k4','k5','center','scale','width_r','width_g','width_b','threshold','alpha_expected','draw','expected')
WIDTHS=(0,1,7,8,9,15,16,17,23,24,31,32,63,64,127,128,255,256,511,512,1023,1024,2047,2048,4095)


def signed9(v):return ((v+256)&511)-256

def expand(v):return signed9(v-128)+128

def equation(a,b,c,d):return ((expand(a)-expand(b))*signed9(c)+128)//256+expand(d)

def clamp(v):return max(0,min(255,expand(v)))

def rgb(word):return tuple((word>>s)&255 for s in (24,16,8))

def packed(channels,alpha=255):return sum(v<<s for v,s in zip(tuple(channels)+(alpha,),(24,16,8,0)))


def key_alpha(pixel,center,scale,width):
    remaining=[]
    for value,origin,slope,extent in zip(pixel,center,scale,width):
        # Preserve the product's eight fractional bits through alpha fixup.
        distance=(value-origin)*slope+128
        magnitude=abs(distance)
        if distance>0 and distance%16==8:magnitude-=16
        remaining.append(extent*16-magnitude)
    return max(0,min(255,min(remaining)))


def case(kind,parameter=0,**values):
    c=dict.fromkeys(FIELDS,0)
    c.update(kind=kind,parameter=parameter,prim=0x30a0e980,env=0xb0753780,draw=1)
    c.update(values)
    p,e=rgb(c['prim']),rgb(c['env'])
    if kind==0:
        c['fraction']=parameter
        result=[equation(a,b,parameter,b) for a,b in zip(p,e)]
    elif kind==1:
        c['fraction']=parameter
        alpha=equation(c['prim']&255,c['env']&255,parameter,c['env']&255)
        c['alpha_expected']=alpha
        result=[equation(a,b,alpha,b) for a,b in zip(p,e)]
    elif kind==2:
        c['k4']=parameter;c['k5']=128
        result=[equation(a,parameter,128,b) for a,b in zip(p,e)]
    elif kind==3:
        c['k5']=parameter
        result=[equation(a,b,parameter,b) for a,b in zip(p,e)]
    elif kind==4:
        c['center']=packed((parameter,parameter^0xa5,(parameter+73)&255),0)
        result=[equation(a,b,128,d) for a,b,d in zip(p,rgb(c['center']),e)]
    elif kind==5:
        c['scale']=packed((parameter,(parameter+73)&255,parameter^0xa5),0)
        result=[equation(a,b,co,b) for a,b,co in zip(p,e,rgb(c['scale']))]
    elif kind==6:
        alpha=key_alpha(p,rgb(c['center']),rgb(c['scale']),[c['width_'+k] for k in 'rgb'])
        c['alpha_expected']=alpha
        c['threshold']=max(0,min(255,alpha+(parameter%3)-1))
        c['draw']=int(alpha>=c['threshold'])
        result=list(p)  # Key mode bypasses RGB arithmetic using subtract-A.
    else:raise AssertionError(kind)
    c['expected']=packed(map(clamp,result))
    return c


def key_case(channel,width,difference,slope,index):
    pixel=[96,128,160];center=list(pixel);scale=[255]*3;limits=[4095]*3
    pixel[channel]=255 if difference>=0 else 0
    center[channel]=pixel[channel]-difference
    assert 0<=center[channel]<=255
    scale[channel]=slope;limits[channel]=width
    return case(6,index,prim=packed(pixel),center=packed(center,0),scale=packed(scale,0),
                width_r=limits[0],width_g=limits[1],width_b=limits[2])


def collections():
    out=[('rci_prim_fraction_rgb',[case(0,i) for i in range(256)]),
         ('rci_prim_fraction_alpha',[case(1,i,prim=0xd5631fb1,env=0x25b3e96d) for i in range(256)])]
    for kind,name in ((2,'k4'),(3,'k5')):
        for half in (0,1):out.append((f'rci_{name}_{half}',[case(kind,i) for i in range(half*256,(half+1)*256)]))
    out.extend((('rci_key_center',[case(4,i) for i in range(256)]),
                ('rci_key_scale',[case(5,i) for i in range(256)])))
    widths=[]
    for channel in range(3):
        for width in WIDTHS:
            for negative in (False,True):
                target=(width*16 if negative else width*16-256)//255
                difference=min(255,max(0,target))*(-1 if negative else 1)
                widths.append(key_case(channel,width,difference,255,len(widths)))
    out.append(('rci_key_width',widths))
    ties=[]
    for channel in range(3):
        for delta in (-3,-1,0,1,3):
            for slope in (8,24):
                for width in (7,8,9,15,16,17):
                    ties.append(key_case(channel,width,delta,slope,len(ties)))
    out.append(('rci_key_ties',ties))
    assert [len(v) for _,v in out]==[256]*8+[150,180]
    return out


def render():
    out=['/* Generated original MIT numeric references: tools/generate_rdp_combiner_inputs.py.',
         ' * N64 Programming Manual12.6/15.5.4; SGI RDP Command Summary tables19/22/28-30. */']
    for name,cases in collections():
        out.append(f'static const struct rci_vector {name}[] = {{')
        for c in cases:out.append('    {'+', '.join(f'0x{c[k]:08x}u' if k in ('prim','env','center','scale','expected') else str(c[k]) for k in FIELDS)+'},')
        out.append('};')
    return '\n'.join(out)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--check',action='store_true');a=p.parse_args()
    if a.check:
        if OUTPUT.read_text()!=render():raise SystemExit('Input reference differs; regenerate')
    else:OUTPUT.write_text(render())


if __name__=='__main__':main()
