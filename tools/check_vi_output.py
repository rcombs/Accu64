#!/usr/bin/env python3
"""Decode VI output packets. Observing physical VI output needs analog capture."""
import argparse
import json
from pathlib import Path
import struct

WORDS=9632
SIZE=113016
TYPE_BURSTS=16


def source_pixel(x,y,bpp,witness=False,test_id=2700,profile=0):
    c=x//20
    if witness and y==6 and x%20==10:
        g=((248 if bpp==16 else 255)*(c+1))//8
        return (g//8)*0x0842|1 if bpp==16 else g*0x01010100|0xe0
    if y<4:rgb=0xffffff if ((test_id-2700)|(profile<<3)|128)>>(x//20)&1 else 0
    elif y<8:rgb=0xffffff
    elif y<40:rgb=((y-8)//2)*17*0x010101
    elif y<48:rgb=(0xff0000,0x00ff00,0x0000ff,0x808080)[(y-40)//2]
    else:rgb=(224 if (y if y<56 else x)&1 else 32)*0x010101
    if bpp==32:return rgb<<8|c<<5
    return ((rgb>>19)&31)<<11|((rgb>>11)&31)<<6|((rgb>>3)&31)<<1|c>>2


def type_train(visit):
    """Second-line delayed read endpoints in Count from the CURRENT edge."""
    anchor=visit['anchor']
    train=[]
    mask=0
    previous=visit['open']
    for stamp in visit['stamps']:
        age=(stamp-anchor)&0xffffffff
        if 3150<age<5900 and ((stamp-previous)&0xffffffff)>=25:
            train.append(age)
            cell=sum(age*8>=23833+3944+1972*i for i in range(9))
            mask|=1<<cell
        previous=stamp
    return train,mask


def decode(data):
    if len(data)<64:raise ValueError('Truncated VI output header')
    h=struct.unpack_from('>16I',data)
    kind=bytes(data[:4])
    traces={b'VOB1':0,b'VOP1':18,b'VOC1':8,b'VOD1':72,b'VOI1':80,b'VOR1':0}
    quick=kind==b'VOT2' and h[2]==2721
    if (kind not in (b'VOS1',b'VRB1',b'VHW2',b'VOT1',b'VOT2',*traces)
            or h[1]!=1 or not (quick or 2700<=h[2]<=2707) or h[6] not in (16,32)):
        raise ValueError('Unsupported VI output packet')
    if kind in (b'VOT1',b'VOT2'):
        profile=h[3]==0 if quick else h[2]==2707 and 0xc00<=h[3]<=0xc0f
        height=205 if quick else 0 if h[3]==0xc08 else 237
        if (not profile or h[4:7]!=(320,height,32) or h[10] or h[12]!=5120
                or h[13]!=(300 if 0xc09<=h[3]<=0xc0c else 0)):
            raise ValueError('Unsupported pixel type probe')
        banks_offset=376
    elif kind in traces:
        widths=(160,320,640) if kind in (b'VOC1',b'VOD1',b'VOI1') else (160,320)
        heights=(99,) if kind in (b'VOD1',b'VOI1') else (1,63,237)
        if h[4] not in widths or h[5] not in heights or h[10] or h[12]!=5120 or h[13]!=300:
            raise ValueError('Unsupported scanout layout')
        banks_offset=376
    elif kind==b'VHW2':
        if h[4:6]!=(736,240) or h[10] or h[12]!=736*248:
            raise ValueError('Unsupported window chart layout')
        banks_offset=376
    else:
        if h[4]!=160 or h[5] not in (60,120) or h[10]>64 or h[12]!=160*h[5]+32:
            raise ValueError('Unsupported coverage chart layout')
        lists_offset=376+2*h[12]*4
        banks_offset=lists_offset+64*556
    # VRB1 includes four trailing alignment bytes after the 513-word bank record.
    suffix={b'VOS1':0,b'VHW2':2052,b'VRB1':2056,b'VOT1':2056+64*1312+300*24}
    suffix[b'VOT2']=2056+TYPE_BURSTS*1312 if quick else suffix[b'VOT1']
    if kind in traces:
        suffix[kind]=2052+(300*4*(128+traces[kind]) if traces[kind] else 0)
    if kind==b'VOR1':suffix[kind]=2052+300*40*20
    if len(data)!=banks_offset+suffix[kind]:
        raise ValueError('Truncated or oversized VI output packet')
    log=struct.unpack_from('>4I2Q4IQ2I',data,64)
    fields=('magic','version','id','parameter','width','height','bpp','aa','profile','control','lists','complete','words','fields_requested','started','ended')
    d=dict(zip(fields,h));d.pop('magic')
    d.update(checks=log[0],failures=log[1],elapsed_count=log[-1],
             first_failure=dict(zip(('arm','field','actual','expected'),log[2:6])))
    d['rdp']=dict(zip(('claimed','log','status','mask','dp','restored_status','restored_mask','restored_dp'),struct.unpack_from('>8I',data,128)))
    for name,offset in [('saved',160),('programmed',216),('restored',272)]:d[name]=struct.unpack_from('>14I',data,offset)
    d.update(zip(('first_field','last_field','fields_seen','video_owned'),struct.unpack_from('>4I',data,328)))
    d['witness']=struct.unpack_from('>8I',data,344)
    d['format']=kind.decode()
    if kind!=b'VOS1':
        d['test_address']=struct.unpack_from('>I',data,banks_offset)[0]
        d['banks']={name:struct.unpack_from('>128I',data,banks_offset+4+512*i)
                    for i,name in enumerate(('original','prepared','stopped','restored'))}
        if kind in (b'VOT1',b'VOT2'):
            n=d['witness'][4]
            if n>(TYPE_BURSTS if quick else 64) or d['fields_seen']>h[13]:
                raise ValueError('Too many type probe samples')
            d['pixel_type']=d['control']&3
            names=['initial_mi','hold_count','hold_current','hold_mi' if kind==b'VOT1' else 'sample_mi',
                   'bursts','repaint_current' if quick else 'inner_control','ack_mi']
            if kind==b'VOT2':names.append('timing_failures')
            d.update(zip(names,d['witness']))
            d['visits']=[]
            for i in range(n):
                words=struct.unpack_from('>328I',data,2432+i*1312)
                v=dict(zip('before open end after mi control checksum'.split(),words))
                v['stamps']=words[8:]
                v['slow_intervals']=sum((b-a)&0xffffffff >= 25 for a,b in zip(words[8:],words[9:]))
                if kind==b'VOT2':
                    v['anchor']=words[7]
                    if v['control']&3:
                        v['train'],v['mask']=type_train(v)
                d['visits'].append(v)
            names='enter inner early_mi late_mi leave outer'.split()
            d['bands']=[dict(zip(names,struct.unpack_from('>6I',data,86400+i*24)))
                        for i in range(d['fields_seen'])]
            return d
        if kind in traces:
            if d['fields_seen']>300:raise ValueError('Too many scanout visits')
            d.pop('profile')
            if kind==b'VOB1':
                d['hashes']=d['witness'][:2]
                return d
            if kind==b'VOR1':
                d['operation'],d['rows']=d['witness'][:2]
                if d['rows']!=40 or d['operation']>15:raise ValueError('Invalid raster schedule')
                d['visits']=[list(struct.iter_unpack('>5I',data[i:i+800]))
                             for i in range(2428,2428+800*d['fields_seen'],800)]
                return d
            if kind==b'VOI1':
                gate,target=d['witness'][:2]
                arg=d['parameter']
                if (not 0xac0<=arg<=0xadf or target!=(88 if (arg&12)==12 else 24)
                        or gate!=2384+8*(arg&3)):
                    raise ValueError('Invalid interrupt schedule')
                d.update(delay=gate,target_address=target,visits=[])
                for i in range(d['fields_seen']):
                    offset=2428+i*832
                    events=[]
                    for j in range(3):
                        v=struct.unpack_from('>26I',data,offset+j*104)
                        events.append(dict(open=v[0],close=v[1],rise=v[2:10],
                                           prior=v[10],offer=v[11],end=v[12],post=v[13:21],
                                           current=v[21],mi=v[22],cause=v[23],compare=v[24],gate=v[25]))
                    stop,ctrl=struct.unpack_from('>2I',data,offset+312)
                    line=struct.unpack_from('>128I',data,offset+320)
                    d['visits'].append(dict(ack=events[0],race=events[1],commit=events[2],
                                            stop=stop,control=ctrl,line=line))
                return d
            if kind==b'VOD1':
                gate,target,wide,step=d['witness'][:4]
                if target not in (24,88) or step not in (1,0xffffffff):
                    raise ValueError('Invalid deadline schedule')
                d.update(delay=gate,target_address=target,extended_window=wide,
                         end_step=1 if step==1 else -1,visits=[])
                for i in range(d['fields_seen']):
                    offset=2428+i*800
                    lo,hi=struct.unpack_from('>2I',data,offset)
                    stamps=[dict(zip(('offer','fence','current','horizontal'),row))
                            for row in struct.iter_unpack('>4I',data[offset+8:offset+280])]
                    stop,ctrl=struct.unpack_from('>2I',data,offset+280)
                    line=struct.unpack_from('>128I',data,offset+288)
                    d['visits'].append(dict(lo=lo,hi=hi,stamps=stamps,stop=stop,control=ctrl,line=line))
                return d
            if kind==b'VOP1':
                names='delay count loaded lo158 hi158 lo hi open0 open1 open2 finish end beam reads bad ri_before ri_after control'
                d['phase_origin'],d['phase'],d['port']=d['witness'][:3]
                if d['port']>2:raise ValueError('Invalid pressure port mode')
            else:
                names='lo hi first last fence current stop control'
                d['mask'],d['delay']=d['witness'][:2]
                bank=d['witness'][2]
                if bank not in (0,64):raise ValueError('Invalid commit bank')
                d['target_address']=24+bank
            n=traces[kind]
            d['visits']=[]
            for i in range(d['fields_seen']):
                offset=2428+i*4*(128+n)
                visit=dict(zip(names.split(),struct.unpack_from(f'>{n}I',data,offset)))
                if d.get('port') and i<299:
                    if d['port']==2:visit['port_reads']=struct.unpack_from('>2I',data,offset+4*n)
                else:
                    visit['line']=struct.unpack_from('>128I',data,offset+4*n)
                d['visits'].append(visit)
            return d
        if kind==b'VHW2':
            regs=d['programmed']
            d['window']=dict(start=regs[9]>>16,end=regs[9]&1023,dx=regs[12]&4095,
                             offset=regs[12]>>16,tag=d.pop('profile'),pattern=d['witness'][2],
                             hashes=d['witness'][:2])
            return d
        d['retained_words']=[d['banks']['stopped'][4*(i//2)+i%2] for i in range(32)]
    d['source']=[struct.unpack_from(f'>{h[12]}I',data,376+which*h[12]*4) for which in (0,1)]
    d['submissions']=[]
    for i in range(h[10]):
        words=struct.unpack_from('>139I',data,lists_offset+i*556)
        if words[10]>128:raise ValueError('VOS1 command count exceeds capacity')
        d['submissions'].append({'io':dict(zip(('begin','end','start_seen','end_seen','current','status','mi','ack','elapsed','complete'),words[:10])),
                                 'words':words[10],'commands':words[11:]})
    return d


def framebuffer_rgb(packet,phase=0):
    """Return source RGB bytes, without VI filters or stored coverage bits.

    RGBA16 five-bit components are expanded by bit replication for viewing.
    Both recorded checkpoints precede the destructive coverage witnesses.
    """
    if phase not in (0,1):raise ValueError('Unknown source checkpoint')
    if 'source' not in packet:raise ValueError('This packet has no framebuffer snapshots')
    words=packet['source'][phase];rgb=bytearray()
    for pixel in range(packet['width']*packet['height']):
        if packet['bpp']==32:
            value=words[16+pixel]
            rgb.extend((value>>shift)&255 for shift in (24,16,8))
        else:
            value=(words[16+pixel//2]>>(16 if pixel%2==0 else 0))&65535
            for shift in (11,6,1):
                component=(value>>shift)&31
                rgb.append((component<<3)|(component>>2))
    return bytes(rgb)


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('capture',type=Path);p.add_argument('--check',action='store_true')
    p.add_argument('--source-image',type=Path,help='Export the unfiltered source framebuffer as PNG (requires Pillow)')
    p.add_argument('--source-phase',choices=('before','after'),default='before',help='Source checkpoint relative to VI scanout')
    a=p.parse_args();d=decode(a.capture.read_bytes())
    if a.source_image:
        if "source" not in d:p.error("This packet has no framebuffer snapshots")
        try:from PIL import Image
        except ImportError:p.error('Pillow is required for source-image export')
        Image.frombytes('RGB',(d['width'],d['height']),framebuffer_rgb(d,int(a.source_phase=='after'))).save(a.source_image,format='PNG')
    print(json.dumps(d,indent=2))
    if a.check and (not d['complete'] or not d['checks'] or d['failures'] or d['video_owned'] or d['rdp']['claimed']):raise SystemExit(1)
    if a.check and d['format']=='VOT2' and (d['timing_failures'] or d['bursts']!=(TYPE_BURSTS if d['id']==2721 else 64)
            or d['fields_seen']!=d['fields_requested']):raise SystemExit(1)


if __name__=='__main__':main()
