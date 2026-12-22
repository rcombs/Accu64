#!/usr/bin/env python3
"""Independent integer texture-address and three-point-filter references."""
import argparse
from pathlib import Path

OUTPUT=Path(__file__).resolve().parents[1]/"src/rdp/rdp_coordinate_vectors.inc"
FIELDS=("kind","mode","smask","tmask","smirror","tmirror","sclamp","tclamp","sshift","tshift",
        "sl","tl","sh","th","s","t","dsdx","dtdy","pattern","reserved")
FRACTIONS=(0,1,7,8,15,16,17,24,31)


def signed16(value):
    value &= 65535
    return value-65536 if value&32768 else value


def texture_word(x,y,pattern=0):
    return ((x*x+3*y+1+7*pattern)&31)<<11 | ((y*y+5*x+3+11*pattern)&31)<<6 | ((x*7+y*11+5+13*pattern)&31)<<1 | 1


def texel(x,y,pattern=0):
    word=texture_word(x,y,pattern)
    channels=[(word>>shift)&31 for shift in (11,6,1)]
    return tuple((v<<3)|(v>>2) for v in channels)


def coordinate(value,lo,hi,shift,clamp,mask):
    value=max(-32768,min(32767,value))
    value=value>>shift if shift<11 else signed16(value<<(16-shift))
    if clamp or not mask:
        if value>>3 >= hi:
            return (((hi>>2)-(lo>>2))&1023)<<5
        return max(value-(lo<<3),0)
    return value-(lo<<3)


def address(value,mask,mirror):
    if not mask:return value
    if mirror and value&(1<<mask):value=~value
    return value&((1<<mask)-1)


def blend(c00,c10,c01,c11,fs,ft,mode):
    if mode==2 and fs==ft==16:
        return (c00+c10+c01+c11+2)>>2
    if fs+ft<32:
        return c00+(((c10-c00)*fs+(c01-c00)*ft+16)>>5)
    return c11+(((c10-c11)*(32-ft)+(c01-c11)*(32-fs)+16)>>5)


def sample(c,x,y):
    s=coordinate(c["s"]+((x*c["dsdx"])>>5),c["sl"],c["sh"],c["sshift"],c["sclamp"],c["smask"])
    t=coordinate(c["t"]+((y*c["dtdy"])>>5),c["tl"],c["th"],c["tshift"],c["tclamp"],c["tmask"])
    sx,ty=s>>5,t>>5
    xs=[address(sx+i,c["smask"],c["smirror"]) for i in range(2)]
    ys=[address(ty+i,c["tmask"],c["tmirror"]) for i in range(2)]
    # Point mode doesn't consume the unused neighbor outside a clamped tile.
    if not c["mode"]:return texel(xs[0],ys[0],c["pattern"])
    # A coordinate already clamped to the last texel has zero fraction;
    # its unused +1 tap is the same border texel, not an out-of-tile read.
    if (c["sclamp"] or not c["smask"]) and sx==((c["sh"]>>2)-(c["sl"]>>2)):
        xs[1]=xs[0]
    if (c["tclamp"] or not c["tmask"]) and ty==((c["th"]>>2)-(c["tl"]>>2)):
        ys[1]=ys[0]
    assert all(0<=i<8 for i in xs+ys),(c,xs,ys)
    a,b,d,e=(texel(xs[ix],ys[iy],c["pattern"]) for ix,iy in ((0,0),(1,0),(0,1),(1,1)))
    return tuple(blend(a[k],b[k],d[k],e[k],s&31,t&31,c["mode"]) for k in range(3))


def case(**values):
    c={k:0 for k in FIELDS}
    c.update(s=64,t=64,sh=28,th=28,dsdx=1024,dtdy=1024)
    c.update(values)
    return c


def transforms():
    out=[]
    for smask in (1,2,3):
        for tmask in (1,2,3):
            for mirrors in range(4):
                for style in range(2):
                    out.append(case(kind=0,smask=smask,tmask=tmask,smirror=mirrors&1,tmirror=mirrors>>1,
                        s=-65 if not style else ((1<<smask)-2)*32+17,
                        t=-33 if not style else ((1<<tmask)-1)*32+7,
                        dsdx=1280 if not style else 768,dtdy=1536 if not style else 1280,
                        pattern=len(out)&1))
    for smask in (1,2,3):
        for tmask in (1,2,3):
            out.append(case(kind=1,smask=smask,tmask=tmask,smirror=1,tmirror=1,sclamp=1,tclamp=1,
                            sl=5,tl=2,sh=25,th=26,s=-48,t=-24,dsdx=2048,dtdy=4096,pattern=len(out)&1))
    for axis in ("s","t"):
        for value in (-65,-33,-32,-31,-1,0,1,15,16,17,31,32,33,63,64,65):
            out.append(case(kind=2,**{axis:value},dsdx=256,dtdy=512,pattern=len(out)&1))
    for axis in ("s","t"):
        for shift in range(16):
            for style in range(2):
                if not style:
                    value=min(32767,109<<shift) if shift<11 else 96>>(16-shift)
                    c=case(kind=3,**{axis:value,axis+"shift":shift},
                           dsdx=-1024,dtdy=-2048,pattern=len(out)&1)
                else:
                    value=-min(32768,97<<shift) if shift<11 else 0x7001
                    c=case(kind=3,smask=3,tmask=3,sclamp=1,tclamp=1,
                           **{axis:value,axis+"shift":shift},pattern=len(out)&1)
                    if shift<11:c[axis+"clamp"]=0;c[axis+"mirror"]=1
                out.append(c)
    assert len(out)==177
    return out


def filters():
    return [case(kind=4,mode=mode,smask=3,tmask=3,s=32+fs,t=64+ft,pattern=(i+j)&1)
            for i,fs in enumerate(FRACTIONS) for j,ft in enumerate(FRACTIONS) for mode in (1,2)]


def filter_edges():
    out=[]
    for mask in (1,2,3):
        for mirrors in range(4):
            for style in range(2):
                for mode in (1,2):
                    out.append(case(kind=5,mode=mode,smask=mask,tmask=4-mask,
                        smirror=mirrors&1,tmirror=mirrors>>1,
                        s=-16 if not style else (1<<mask)*32-16,
                        t=(1<<(4-mask))*32-16 if not style else -16,pattern=len(out)&1))
    for explicit in (0,1):
        for origin in ((0,0,28,28),(4,8,28,28),(5,2,25,26)):
            sl,tl,sh,th=origin
            for axis in ("s","t"):
                lo,hi=(sl,sh) if axis=="s" else (tl,th)
                for value in (lo*8-1,lo*8,hi*8-1,hi*8):
                    for mode in (1,2):
                        out.append(case(kind=6,mode=mode,smask=3 if explicit else 0,
                            tmask=3 if explicit else 0,sclamp=explicit,tclamp=explicit,
                            smirror=explicit,tmirror=explicit,sl=sl,tl=tl,sh=sh,th=th,
                            **{axis:value},pattern=len(out)&1))
    assert len(out)==144
    return out


def render():
    out=["/* Generated by tools/generate_rdp_coordinates.py; original MIT references.",
         " * N64 Programming Manual13.4 (addressing),12.5 and14.1 (filtering). */",
         "static const uint16_t rco_textures[2][64] = {"]
    for pattern in (0,1):
        out.append("    {"+", ".join(f"0x{texture_word(x,y,pattern):04x}" for y in range(8) for x in range(8))+"},")
    out.append("};")
    for name,collection in (("rco_transforms",transforms()),("rco_filters",filters()),
                            ("rco_filter_edges",filter_edges())):
        out.append(f"static const struct rco_vector {name}[] = {{")
        for c in collection:
            rgb=[sample(c,x,y) for y in range(2) for x in range(8)]
            out.append("    {"+", ".join(str(c[k]) for k in FIELDS)+",")
            out.append("     {"+", ".join(f"0x{r:02x}{g:02x}{b:02x}ffu" for r,g,b in rgb)+"}},")
        out.append("};")
    return "\n".join(out)+"\n"


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--check",action="store_true")
    args=p.parse_args()
    if args.check:
        if OUTPUT.read_text()!=render():raise SystemExit("Coordinate fixture differs; regenerate")
    else:OUTPUT.write_text(render())


if __name__=="__main__":main()
