#!/usr/bin/env python3
"""Bake a personal single-line RGBA atlas for standalone LiveShell (GPL-3.0).

Offline dependency: Pillow. Explicit codepoint lists also need fontTools to
check font coverage. Rendering on the PS5 needs only the generated pixels and
metrics. No font binary is copied. This defines provided-pixel metrics, not
Wallpaper Engine point-size/DPI or shaping compatibility.
"""
from pathlib import Path
from io import BytesIO
import argparse,hashlib,json,math
from PIL import ImageFont,features,__version__ as pillow_version
MAX_FONT=16*1024*1024

def sha(data):return hashlib.sha256(data).hexdigest()

def validate_codepoints(codepoints):
    if not isinstance(codepoints,list) or not 1<=len(codepoints)<=512:
        raise ValueError('Codepoints must be a JSON array with 1..512 entries')
    seen=set()
    for cp in codepoints:
        if (type(cp) is not int or not 32<=cp<=0x10FFFF or 0x7F<=cp<=0x9F
                or 0x2028<=cp<=0x2029 or 0xD800<=cp<=0xDFFF):
            raise ValueError(f'Invalid single-line Unicode scalar: {cp!r}')
        if cp in seen:
            raise ValueError(f'Duplicate codepoint U+{cp:04X}')
        seen.add(cp)
    return codepoints


def covered_codepoints(font_path,face,codepoints):
    try:
        from fontTools.ttLib import TTFont, TTLibError
    except ImportError as error:
        raise ValueError('Explicit codepoint lists require fontTools (python -m pip install fonttools)') from error
    try:
        with TTFont(font_path,fontNumber=face,lazy=True) as font:
            cmap=font.getBestCmap() or {}
            return [cp for cp in codepoints if cp in cmap and font.getGlyphID(cmap[cp])!=0]
    except TTLibError as error:
        raise ValueError(f'Cannot read the selected font face Unicode cmap: {error}') from error


def raster_font(font_path,em,face):
    with font_path.open('rb') as source:
        header=source.read(20)
    if header[:4] not in (b'wOFF',b'wOF2'):
        return ImageFont.truetype(str(font_path),em,index=face,layout_engine=ImageFont.Layout.BASIC)
    if face!=0 or len(header)!=20 or not 0<int.from_bytes(header[16:20],'big')<=MAX_FONT:
        raise ValueError('Invalid or oversized WOFF font')
    try:
        from fontTools.ttLib import TTFont, TTLibError
    except ImportError as error:
        raise ValueError('WOFF conversion requires fontTools') from error
    data=BytesIO()
    try:
        with TTFont(font_path,recalcTimestamp=False) as font:
            font.flavor=None
            font.save(data)
    except (ImportError,TTLibError) as error:
        raise ValueError(f'Cannot convert WOFF font: {error}') from error
    if data.getbuffer().nbytes>MAX_FONT:
        raise ValueError('Decoded font exceeds 16 MiB')
    data.seek(0)
    return ImageFont.truetype(data,em,layout_engine=ImageFont.Layout.BASIC)


def bake(font_path,output,em=128,face=0,codepoints=None,extra_codepoints=None):
    font_path=Path(font_path).resolve(strict=True);output=Path(output).absolute()
    if not font_path.is_file() or not 0<font_path.stat().st_size<=MAX_FONT:raise ValueError('Font must be a regular file <=16MiB')
    if output.exists():raise ValueError('Output directory must be new')
    if not isinstance(em,int) or not 1<=em<=256 or not isinstance(face,int) or not 0<=face<=255:raise ValueError('Invalid raster em or face index')
    before=sha(font_path.read_bytes())
    font=raster_font(font_path,em,face)
    if codepoints is not None:
        codepoints=validate_codepoints(codepoints)
        covered=set(covered_codepoints(font_path,face,codepoints))
        for cp in codepoints:
            if cp not in covered:
                raise ValueError(f'Selected font face has no glyph for U+{cp:04X}')
    if extra_codepoints is not None:
        extra_codepoints=validate_codepoints(extra_codepoints)
        if len(extra_codepoints)>512-95 or any(cp<=126 for cp in extra_codepoints):
            raise ValueError('Supplemental Unicode lists require at most 417 non-ASCII scalars')
        covered=covered_codepoints(font_path,face,extra_codepoints)
        if covered:
            codepoints=[*range(32,127),*covered]
    glyphs=[];coverages={};width=1024;gutter=16;gap=1
    for cp in range(32,127) if codepoints is None else codepoints:
        mask,offset=font.getmask2(chr(cp),mode='L',anchor='ls');bounds=mask.getbbox();advance=float(font.getlength(chr(cp)))
        if not math.isfinite(advance) or not 0<=advance<=4096:raise ValueError('Invalid glyph advance')
        if bounds:
            l,t,r,b=bounds;w,h=r-l,b-t;source=bytes(mask)
            coverages[cp]=b''.join(source[y*mask.size[0]+l:y*mask.size[0]+r] for y in range(t,b))
            g=dict(cp=cp,x=0,y=0,w=w+2*gutter,h=h+2*gutter,bearingX=offset[0]+l-gutter,bearingY=-(offset[1]+t)+gutter,advance=advance)
            g['ink']=dict(x=0,y=0,w=w,h=h,bearingX=offset[0]+l,bearingY=-(offset[1]+t))
        else:g=dict(cp=cp,x=0,y=0,w=0,h=0,bearingX=0,bearingY=0,advance=advance,ink=dict(x=0,y=0,w=0,h=0,bearingX=0,bearingY=0))
        if abs(g['bearingX'])>4096 or abs(g['bearingY'])>4096:raise ValueError('Invalid glyph bearing')
        glyphs.append(g)
    x=y=gap;shelf=0
    for g in glyphs:
        if not g['w'] or not g['h']:continue
        if g['w']+2*gap>width:raise ValueError('Glyph exceeds atlas width')
        if x+g['w']+gap>width:x=gap;y+=shelf+2*gap;shelf=0
        g['x']=x;g['y']=y;g['ink']['x']=x+gutter;g['ink']['y']=y+gutter;x+=g['w']+2*gap;shelf=max(shelf,g['h'])
    used=y+shelf+gap;height=1
    while height<used:height*=2
    if height>2048:raise ValueError(('ASCII atlas' if codepoints is None else 'Unicode atlas')+' exceeds2048px; reduce --em')
    rgba=bytearray(b'\xff\xff\xff\x00'*(width*height))
    for g in glyphs:
        if not g['w'] or not g['h']:continue
        coverage=coverages[g['cp']];ink=g['ink']
        for row in range(ink['h']):
            start=((ink['y']+row)*width+ink['x'])*4+3
            rgba[start:start+ink['w']*4:4]=coverage[row*ink['w']:(row+1)*ink['w']]
    ascent,descent=font.getmetrics()
    if not 0<=ascent<=4096 or not 0<=descent<=4096:raise ValueError('Invalid font vertical metrics')
    if sha(font_path.read_bytes())!=before:raise ValueError('Source font changed during conversion')
    metrics=dict(schema='liveshell-font-atlas-v1',font=font.getname()[0],rasterEm=em,ascent=ascent,descent=descent,
        atlas=dict(file='raw.rgba',width=width,height=height,format='straight RGBA8',rgbAllPixels=255,alpha='FreeType grayscale coverage',gutter=gutter,packingGap=gap,rows='top-down',sha256=sha(rgba)),glyphs=glyphs,
        source=dict(path=str(font_path),sha256=before,faceIndex=face,family=font.getname()[0],style=font.getname()[1]),
        provider=dict(Pillow=pillow_version,FreeType=features.version('freetype2'),layout='BASIC'),
        scope='Printable ASCII, single line, no kerning/shaping; personal conversion; no Wallpaper Engine point-size/DPI equivalence')
    if codepoints is not None:
        metrics['scope']='Explicit Unicode codepoints, single line, no kerning/shaping; personal conversion; no Wallpaper Engine point-size/DPI equivalence'
    output.mkdir(parents=True,exist_ok=False)
    (output/'raw.rgba').write_bytes(rgba)
    (output/'metrics.json').write_text(json.dumps(metrics,indent=2,ensure_ascii=True)+'\n',encoding='utf-8',newline='\n')
    return dict(output=str(output),bytes=len(rgba),width=width,height=height,rawSHA256=sha(rgba),fontSHA256=before)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('font');parser.add_argument('--out',required=True);parser.add_argument('--em',type=int,default=128);parser.add_argument('--face',type=int,default=0)
    codepoint_options=parser.add_mutually_exclusive_group()
    codepoint_options.add_argument('--codepoints',type=Path,help='JSON array of 1..512 unique Unicode scalar integers; defaults to printable ASCII')
    codepoint_options.add_argument('--extra-codepoints',type=Path,help='Add covered Unicode scalars to the printable ASCII atlas')
    args=parser.parse_args()
    try:
        if args.extra_codepoints is not None:
            codepoints=json.loads(args.extra_codepoints.read_text(encoding='utf-8'))
            result=bake(args.font,args.out,args.em,args.face,extra_codepoints=validate_codepoints(codepoints))
        elif args.codepoints is None:
            result=bake(args.font,args.out,args.em,args.face)
        else:
            codepoints=json.loads(args.codepoints.read_text(encoding='utf-8'))
            if codepoints is None:
                parser.error('Codepoints must be a JSON array with 1..512 entries')
            result=bake(args.font,args.out,args.em,args.face,codepoints)
    except (OSError,ValueError) as error:
        parser.error(str(error))
    print(json.dumps(result,indent=2))
if __name__=='__main__':main()
