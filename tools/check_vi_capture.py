#!/usr/bin/env python3
"""Check a VI chart's visible identity and framing, not filter pixel accuracy."""
import argparse
import json
from pathlib import Path
from statistics import median


def verify_image(image,test_id,profile,box):
    if not 2700<=test_id<=2707 or not 0<=profile<16:raise ValueError('Unknown VI fixture identity')
    if image.width<=32 or image.height<=32:raise ValueError('Capture is a placeholder')
    x0,y0,x1,y1=box
    if not (0<=x0<x1<=image.width and 0<=y0<y1<=image.height):raise ValueError('Chart box is outside the image')
    image=image.convert('RGB');w=x1-x0;h=y1-y0

    def sample(x,y):
        # Medians suppress analog noise. The box describes the entire160x60
        # source chart in capture coordinates, established with a live control.
        left=max(x0,round(x0+(x-1.5)*w/160));right=min(x1,max(left+1,round(x0+(x+1.5)*w/160)))
        top=max(y0,round(y0+(y-.3)*h/60));bottom=min(y1,max(top+1,round(y0+(y+.3)*h/60)))
        pixels=list(image.crop((left,top,right,bottom)).getdata())
        return [float(median(p[c] for p in pixels)) for c in range(3)]

    barcode=[sum(sample(20*c+10,2))/3 for c in range(8)]
    observed=sum((v>=127.5)<<c for c,v in enumerate(barcode))
    expected=128|(test_id-2700)|(profile<<3)
    witness=[sum(sample(20*c+10,6))/3 for c in range(8)]
    ramp=[sum(sample(150,9+2*i))/3 for i in range(16)]
    # These are broad framing controls. No analog RGB tolerance or exact
    # digital VI reference is inferred from a camera's transfer function.
    if observed!=expected:raise ValueError(f'Wrong/stale chart identity: {observed:02x}, expected {expected:02x}')
    if min(witness)<127.5 or ramp[-1]-ramp[0]<100:raise ValueError('Chart white band/ramp framing control failed')
    return {'test_id':test_id,'profile':profile,'observed':observed,'expected':expected,
            'size':list(image.size),'chart_box':list(box),'barcode_luma':barcode,
            'witness_luma':witness,'gray_ramp_luma':ramp,'passed':True}


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('image',type=Path)
    p.add_argument('--id',type=int,required=True);p.add_argument('--profile',type=int,required=True)
    p.add_argument('--chart-box',type=int,nargs=4,required=True,metavar=('LEFT','TOP','RIGHT','BOTTOM'))
    a=p.parse_args()
    try:from PIL import Image
    except ImportError:p.error('Pillow is required for analog capture checks')
    print(json.dumps(verify_image(Image.open(a.image),a.id,a.profile,a.chart_box),indent=2))


if __name__=='__main__':main()
