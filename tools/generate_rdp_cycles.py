#!/usr/bin/env python3
"""Independent numeric references for texture routing, mip selection and LOD."""
import argparse
from pathlib import Path
OUTPUT=Path(__file__).resolve().parents[1]/'src/rdp/rdp_cycle_vectors.inc'
FIELDS=('kind','mode','cycle','tile','maximum','ds','dt','minimum','route','alpha','pattern','spatial','tile0','tile1','fraction','reserved')
STEPS=(16,48,96,192,384,768,1536,3072,4096)


def texture(x,y,pattern,spatial):
    intensity=(19+29*y+73*pattern+(7*x*x if spatial else 0))&255
    alpha=(243-31*y+47*pattern+(17*x if spatial else 0))&255
    return intensity<<8|alpha


def lod(ds,dt,maximum,minimum,mode,tile):
    # Hardware magnitude complements negative differences; it does not add 1.
    d=max(v if v>=0 else ~v for v in (ds,dt))
    magnify=d<32
    level=max(0,d.bit_length()-6)
    distant=level>=maximum
    if magnify:
        distant=maximum==0
        fraction=(max(minimum,d)<<3)-(256 if mode==1 else 0) if mode else (255 if distant else 0)
    elif distant and not mode:fraction=255
    else:fraction=((d<<3)>>level)&255
    level=maximum if distant else level
    if mode==2:
        a=(tile+level+(0 if magnify else 1))&7
        b=(tile+level+(1 if distant or magnify else 2))&7
    else:
        a=(tile+level)&7
        b=a if distant or (magnify and not mode) else (a+1)&7
    return a,b,fraction


def case(**values):
    c={k:0 for k in FIELDS};c.update(cycle=2,maximum=7,ds=32);c.update(values)
    if c['kind'] in (1,2):
        c['tile0'],c['tile1'],c['fraction']=lod(c['ds'],c['dt'],c['maximum'],c['minimum'],c['mode'],c['tile'])
    else:c['tile0']=c['tile'];c['tile1']=(c['tile']+1)&7
    return c


def expected(c,x):
    if c['kind']==2:
        f=c['fraction']
        return tuple(base+((scale*f+128)>>8) for scale,base in ((64,128),(96,112),(112,128)))
    # Raw cycle-1 TEX0 is the second tile. Raw cycle-1 TEX1 is pipelined
    # from the first tile at the following pixel in the traversal direction.
    route=c['route']
    tile=c['tile0'] if route in (0,3,4,5) else c['tile1']
    tx=(x+4-(1 if route in (3,5) else 0))&7 if c['spatial'] else 0
    word=texture(tx,tile,c['pattern'],c['spatial'])
    v=word&255 if c['alpha'] else word>>8
    return (v,v,v)


def collections():
    routing=[]
    for tile in range(8):
        for pattern in (0,1):
            for alpha in (0,1):
                for route in range(4):routing.append(case(tile=tile,pattern=pattern,alpha=alpha,route=route))
    for tile in (0,7):
        for pattern in (0,1):
            for alpha in (0,1):
                for route in (4,5):routing.append(case(tile=tile,pattern=pattern,alpha=alpha,route=route,cycle=1))
    out=[('rcy_routing',routing)]
    for mode in (0,1,2):
        for alpha in (0,1):
            cases=[]
            for maximum in range(8):
                for j,step in enumerate(STEPS):
                    for route in (0,1):
                        axis=(j+maximum)&1
                        cases.append(case(kind=1,mode=mode,alpha=alpha,maximum=maximum,
                            tile=(maximum+j)&7,pattern=(maximum+j+route)&1,route=route,
                            ds=0 if axis else step,dt=step if axis else 0))
            out.append((f'rcy_lod_{mode}_{alpha}',cases))
    fractions=[]
    steps=(-65,-64,-33,-32,-31,-1,0,1,7,8,15,16,17,24,31,32,33,47,48,63,64,65,96,127,128)
    for mode in (0,1,2):
        for minimum in (0,31):
            for step in steps:fractions.append(case(kind=2,mode=mode,minimum=minimum,ds=step,maximum=3))
        for step in (0,8,16,31,32,48,64):fractions.append(case(kind=2,mode=mode,minimum=17,ds=step,maximum=3))
    out.append(('rcy_fractions',fractions))
    spatial=[case(kind=3,spatial=1,tile=tile,pattern=p,alpha=a,route=r,cycle=1 if r>=4 else 2)
             for tile in (0,7) for p in (0,1) for a in (0,1) for r in range(6)]
    out.append(('rcy_spatial',spatial))
    far=[case(kind=2,mode=m,maximum=mx,ds=d) for m in (0,1,2) for mx in range(4) for d in (16,48,96,192)]
    out.append(('rcy_fraction_limits',far))
    assert [len(v) for _,v in out]==[144]*7+[171,48,48]
    return out


def render():
    out=['/* Generated original MIT numeric references: tools/generate_rdp_cycles.py.',
         ' * N64 Programming Manual13.7,12.6; SGI RDP Command Summary tables12,14,19. */',
         'static const uint16_t rcy_textures[2][2][64] = {']
    for spatial in (0,1):
        out.append('    {')
        for p in (0,1):
            # Each descriptor starts at a source row but samples relative T=0.
            # Precompensate LoadTile's odd-row word exchange in the input image.
            words=[texture(x^(2 if y&1 else 0),y,p,spatial) for y in range(8) for x in range(8)]
            out.append('        {'+', '.join(f'0x{w:04x}' for w in words)+'},')
        out.append('    },')
    out.append('};')
    for name,cases in collections():
        out.append(f'static const struct rcy_vector {name}[] = {{')
        for c in cases:
            out.append('    {'+', '.join(str(c[k]) for k in FIELDS)+',')
            colors=[expected(c,x) for y in range(2) for x in range(8)]
            out.append('     {'+', '.join(f'0x{r:02x}{g:02x}{b:02x}ffu' for r,g,b in colors)+'}},')
        out.append('};')
    return '\n'.join(out)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--check',action='store_true');args=p.parse_args()
    if args.check:
        if OUTPUT.read_text()!=render():raise SystemExit('Cycle reference differs; regenerate')
    else:OUTPUT.write_text(render())


if __name__=='__main__':main()
