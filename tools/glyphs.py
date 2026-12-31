"""Compile just the glyphs used by the fixed-size UI. No runtime font dependency."""
from pathlib import Path
import os, re
from PIL import Image, ImageFont, ImageDraw

base = Path(__file__).resolve().parents[1]
out = base/'build'
fontpath = os.environ.get('PEN_FONT',r'C:\Windows\Fonts\NotoSansSC-VF.ttf')
chars = re.sub(r'[^\u4e00-\u9fff]', '', (base/'native'/'screen.c').read_text('utf8'))
latin = ''.join(chr(i) for i in range(32,127))+'°·×，。、'
panel_chars = '温度功耗外接'
def table(name, sizes):
    data, records = bytearray(), []
    for size, weight in sizes:
        f=ImageFont.truetype(fontpath,size)
        f.set_variation_by_axes([weight])
        codes=set(latin+ (chars if size<=18 and name=='screen' else '')+ (panel_chars if size==12 else ''))
        if size>=24: codes=set('0123456789-.')
        for ch in sorted(codes):
            m, (dx,dy) = f.getmask2(ch, mode='L',anchor='ls')
            width, height=m.size
            records.append((size*65536+ord(ch),len(data),width,height,dx,dy,round(f.getlength(ch))))
            data.extend(bytes(m))
    with (out/f'{name}_font.h').open('w',encoding='ascii') as h:
        h.write('static const Glyph glyphs[] = {\n')
        for r in records:
            h.write('{'+','.join(map(str,r))+'},\n')
        h.write('};\nstatic const unsigned char glyph_data[]={\n')
        for i in range(0,len(data),50):
            h.write(','.join(map(str,data[i:i+50]))+',\n')
        h.write('};\n')

table('screen',[(12,520),(14,560),(16,630),(18,680),(26,720),(34,720)])
s=4
icon=Image.new('RGBA',(150*s,150*s),(0,0,0,0))
d=ImageDraw.Draw(icon)
d.rounded_rectangle((0,0,599,599),radius=156,fill='#101c30')
def arc(r,a,b,c):
    d.arc(((75-r)*s,(81-r)*s,(75+r)*s,(81+r)*s),a,b,fill=c,width=12*s)
for i,c in enumerate(('#6384ff','#65baff','#45e5cd','#d8fa75')):
    arc(55,148+i*61,201+i*61,c)
d.polygon([(65*s,75*s),(116*s,47*s),(83*s,90*s)],fill='#f7ffe9')
d.ellipse((62*s,68*s,88*s,94*s),fill='#f7ffe9')
d.rounded_rectangle((51*s,108*s,99*s,116*s),radius=4*s,fill='#d8fa75')
icon.resize((150,150),Image.Resampling.LANCZOS).save(base/'ui'/'app_icon.png',optimize=True)
