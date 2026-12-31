"""Build the narrowly scoped S6 Pro player overlay from a verified, local launcher."""
from pathlib import Path
from hashlib import sha256
base=Path(__file__).resolve().parents[1]
out=base/'build'
stock=(base/'native'/'video_original.sh').read_bytes().replace(b'\r\n',b'\n')
assert sha256(stock).hexdigest()=='c7bc0456dd46cfb50c5302084eb997b3f864b8732d6bd093bb6b96cbb5f267de'
source=stock.decode()
original='VF="transpose=2,scale=172:560:force_original_aspect_ratio=decrease,pad=172:560:(ow-iw)/2:(oh-ih)/2,setsar=1"'
assert source.count(original)==1
# Keep the exact original route as a fallback if the temporary helper disappears.
source=source.replace(original,original+'''
# Temporary PenBench profile. Only two hardcoded filters, no shell text from the settings file.
FBS=/userdisk/fbstream
FORMAT=bgra
PLANAR=
PROFILE=0
PB=/tmp/penbench-8001797697600226-player
if [ -x "$PB/fbstream" ] && [ -r "$PB/mode" ]; then
    PROFILE=$(head -c 1 "$PB/mode" 2>/dev/null)
    case "$PROFILE" in
        1)
            FBS="$PB/fbstream"
            VF="fps=20,scale=560:172:force_original_aspect_ratio=decrease:flags=area,transpose=2,pad=172:560:(ow-iw)/2:(oh-ih)/2,setsar=1"
            ;;
        2)
            FBS="$PB/fbstream"
            PLANAR=--i420
            FORMAT=yuv420p
            VF="fps=20:eof_action=pass,scale=560:172:force_original_aspect_ratio=decrease:force_divisible_by=2:flags=fast_bilinear:out_color_matrix=bt601:out_range=tv,format=yuv420p,transpose=2,pad=172:560:(ow-iw)/2:(oh-ih)/2,setsar=1"
            ;;
    esac
fi''')
assert source.count('-pix_fmt bgra')==source.count('-threads 1 -ss')==3
source=source.replace('-pix_fmt bgra','-pix_fmt "$FORMAT"')
source=source.replace('/userdisk/fbstream --fps "$FPS"','"$FBS" $PLANAR --fps "$FPS"')
source=source.replace('kill "$VPID" 2>/dev/null','if [ "$RC" != 0 ]; then kill "$VPID" 2>/dev/null; fi')
source=source.replace('done rc=$RC speed=$SPEED','done rc=$RC speed=$SPEED profile=$PROFILE')
assert source.count('"$FBS" $PLANAR')==1 and source.count('-pix_fmt "$FORMAT"')==3
(out/'play_accel.sh').write_text(source,encoding='utf-8',newline='\n')
sink=(out/'fbstream').read_bytes()
assert 4096<len(sink)<64000 and sink[:5]==b'\x7fELF\x01' and sink[18:20]==b'(\0'
with (out/'video_assets.h').open('w',encoding='ascii') as dst:
    for key,content in [('stock',stock),('enhanced',source.encode()),('sink',sink)]:
        dst.write('static const unsigned char video_'+key+'[]={\n')
        for i in range(0,len(content),48):dst.write(','.join(str(n) for n in content[i:i+48])+',\n')
        dst.write('};\n')
        print(key,sha256(content).hexdigest())
