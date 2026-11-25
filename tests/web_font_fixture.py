import pathlib,json,hashlib,copy,argparse
parser=argparse.ArgumentParser(description="Generate authored web font test bundles in an owned empty directory")
parser.add_argument("--out",required=True,type=pathlib.Path)
args=parser.parse_args()
if args.out.is_symlink() or not args.out.is_dir() or any(args.out.iterdir()):
 parser.error("--out must be an existing empty owned directory (not a symlink)")
script_dir=pathlib.Path(__file__).resolve().parent
p=args.out.resolve()
W,H=80,40
one=bytearray(bytes([255,255,255,0])*(W*H));two=bytearray(one)
def rect(pix,x,y,w,h):
 for yy in range(y,y+h):
  for xx in range(x,x+w):pix[(yy*W+xx)*4+3]=255
rect(one,16,16,2,3);rect(two,16,16,3,2);rect(two,56,16,1,4)
def glyph(code,x,y,w,h,bx,by,advance):return dict(code=code,x=x,y=y,width=w,height=h,bearingX=bx,bearingY=by,advance=advance)
space=glyph(32,0,0,0,0,0,0,4)
f1=dict(asset=1,atlasWidth=W,atlasHeight=H,em=32,ascent=24,descent=8,glyphs=[space,glyph(65,0,0,34,35,-16,20,7)])
f2=dict(asset=2,atlasWidth=W,atlasHeight=H,em=32,ascent=24,descent=8,glyphs=[dict(space,advance=6),glyph(65,0,0,35,34,-15,19,11),glyph(66,40,0,33,36,-16,21,13)])
script=(script_dir/'web_font_fixture.js').read_text(encoding='utf8');pixels=[bytes(one),bytes(one),bytes(two)]
assets=[dict(name=name,role=role,offset=i*len(one),length=len(one),width=W,height=H) for i,(name,role) in enumerate([('public-same','color'),('private/one','font'),('private/two','font')])]
manifest=dict(version=13,type='web',title='Authored provided font integration',width=320,height=180,warnings=['Authored tiny provided-atlas integration only.'],assets=assets,web=dict(entry='index.html',html='<canvas id="c" width="64" height="48"></canvas>',css=[],images=[],properties={},scripts=[dict(name='authored.js',source=script)],fonts=[f1,f2],fontFamilies={'face one':0,'face two':1,'__proto__':0,'constructor':0,'tostring':0}))
records={}
def write(name,m,payload):
 text=json.dumps(m,separators=(',',':'),ensure_ascii=True).encode();bundle=b'LSWALL01'+len(text).to_bytes(4,'little')+text+b''.join(payload)
 with (p/(name+'.lsw')).open('xb') as f:f.write(bundle)
 with (p/(name+'.manifest.json')).open('x',encoding='utf8') as f:f.write(json.dumps(m,indent=2)+'\n');records[name]={'SHA256':hashlib.sha256(bundle).hexdigest(),'bytes':len(bundle)}
write('valid',manifest,pixels)
unicode_manifest=copy.deepcopy(manifest)
unicode_manifest['version']=96
unicode_manifest['web']['fonts'][1]['glyphs'][1]['code']=0xFF76
unicode_manifest['web']['fonts'][1]['glyphs'][2]['code']=0x1F680
unicode_manifest['web']['scripts']=[dict(name='unicode.js',source=r'''
const x=document.getElementById('c').getContext('2d');
x.font='32px "Face One", "Face Two"';
const text='\uFF76\u{1F680}';
if(x.measureText(text).width!==24)throw Error('Unicode scalar metrics');
if(x.measureText(text.repeat(64)).width!==24*64)throw Error('128 scalar run');
if(x.measureText(text.repeat(65)).width===24*65)throw Error('bounded scalar run');
if(x.measureText('\uD800').width===11)throw Error('isolated surrogate mapped to atlas');
x.textAlign='center';x.fillStyle='white';x.fillText(text,30,20,12);
const limited=x.getImageData(14,10,32,16).data;
x.clearRect(0,0,64,48);
x.save();x.translate(30,0);x.scale(.5,1);x.fillText(text,0,20);x.restore();
const reference=x.getImageData(14,10,32,16).data;
if(!reference.some((v,i)=>i%4===3&&v)||!limited.every((v,i)=>v===reference[i]))
 throw Error('Unicode font horizontal fillText limit and anchor');
x.clearRect(0,0,64,48);x.textAlign='start';
x.fillStyle='white';x.fillText(text,10,20);
''')]
write('unicode',unicode_manifest,pixels)
for name in ['unicode-legacy','unicode-surrogate','unicode-duplicate']:
 m=copy.deepcopy(unicode_manifest)
 m['web']['scripts']=[dict(name='canary.js',source="throw Error('AUTHORED_CANDIDATE_RAN');")]
 if name=='unicode-legacy':m['version']=95
 if name=='unicode-surrogate':m['web']['fonts'][1]['glyphs'][1]['code']=0xD800
 if name=='unicode-duplicate':m['web']['fonts'][1]['glyphs'][2]['code']=0xFF76
 write(name,m,pixels)
for name in ['bad-role','bad-gutter','bad-map','version12','future-version']:
 m=copy.deepcopy(manifest);data=list(pixels);m['web']['scripts']=[dict(name='canary.js',source="throw Error('AUTHORED_CANDIDATE_RAN');")]
 if name=='bad-role':m['assets'][1]['role']='color'
 if name=='bad-gutter':v=bytearray(data[1]);v[3]=255;data[1]=bytes(v)
 if name=='bad-map':m['web']['fontFamilies']['face one']=99
 if name=='version12':m['version']=12
 if name=='future-version':m['version']=2147483647
 write(name,m,data)
legacy=dict(version=9,type='web',title='Legacy bitmap remains',width=320,height=180,warnings=[],assets=[],web=dict(entry='index.html',html='<canvas id="c" width="64" height="48"></canvas>',css=[],images=[],properties={},scripts=[dict(name='legacy.js',source="const c=document.getElementById('c'),x=c.getContext('2d');x.font='32px \\\"Face One\\\"';if(x.measureText('A').width!==32)throw Error('legacy bitmap width');x.fillStyle='white';x.fillRect(0,0,1,1);")]))
# No special escaping is needed inside this authored JS string.
legacy['web']['scripts'][0]['source']='const x=document.getElementById("c").getContext("2d");x.font=\'32px "Face One"\';if(x.measureText("A").width!==32)throw Error("legacy bitmap width");x.fillStyle="white";x.fillRect(0,0,1,1);'
write('legacy9',legacy,[])
with (p/'fixtures.json').open('x',encoding='utf8') as f:f.write(json.dumps({'fixtures':records,'scriptSHA256':hashlib.sha256(script.encode()).hexdigest(),'publicAndPrivateOnePixelsByteExact':pixels[0]==pixels[1],'oracle':'literal sparse rectangles at integer scale1; no production Canvas/Run gold'},indent=2)+'\n')
print('Authored font fixtures generated, including Unicode scalar validation')
