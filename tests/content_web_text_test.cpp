// Real QuickJS -> native bitmap metrics, state and raster coverage checks.
#include "../src/liveshell_content.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
static void check(bool ok,const std::string& why){if(!ok){std::fprintf(stderr,"FAIL %s\n",why.c_str());std::exit(1);}}
static void writeWebFixture(const char* path, const std::string& manifest) {
 FILE* file = std::fopen(path, "wb");
 check(file, "fixture file");
 check(std::fwrite("LSWALL01", 1, 8, file) == 8, "fixture magic");
 const unsigned size = unsigned(manifest.size());
 for (int i = 0; i < 4; ++i) std::fputc((size >> (8 * i)) & 255, file);
 check(std::fwrite(manifest.data(), 1, size, file) == size, "manifest");
 check(std::fclose(file) == 0, "fixture close");
}

static void checkPositionedText() {
 const char* path = "work/content-host/web-dom-text-check.lsw";
 writeWebFixture(path, R"JSON({"version":1,"type":"web","title":"Positioned DOM text",
   "width":320,"height":180,"assets":[],"web":{
   "html":"<style>html { font-size: 10px; } body { background: blue; color: lime; font-size: 1.2rem; --label-font: 1em/1.4rem monospace; } #label { position: fixed; left: 20px; top: 12px; width: 26px; height: 16px; overflow: hidden; white-space: nowrap; font: var(--label-font); color: red; }</style><body><div id='label'>M</div></body>",
   "properties":{},"scripts":[{"name":"label.js","source":"const label=document.getElementById('label'); const css=getComputedStyle(label); if(css.fontSize!=='12px'||css.fontFamily!=='monospace'||css.lineHeight!=='14px')throw Error('relative shorthand cascade'); setTimeout(()=>{ label.textContent='MMMMMM'; },100); setTimeout(()=>{ label.style.display='none'; },200); setTimeout(()=>{ label.style.display='block'; },300); setTimeout(()=>{ label.textContent='M'; label.style.font='.7rem/.9rem monospace'; },400);"}]}})JSON");

 liveshell_content::Engine engine;
 std::string error;
 check(engine.load(path, error), error);
 std::array<uint8_t, 320 * 180 * 4> frame{};
 const auto render = [&](double time) {
  check(engine.render(frame.data(), time, error), error);
  unsigned ink = 0;
  for (unsigned y = 0; y < 180; ++y) {
   for (unsigned x = 0; x < 320; ++x) {
    const auto* rgba = &frame[(y * 320 + x) * 4];
    if (rgba[0] == 0 && rgba[1] == 0 && rgba[2] == 255 && rgba[3] == 255) continue;
    check(x >= 20 && x < 46 && y >= 12 && y < 28, "positioned DOM text stays inside its clip");
    check(rgba[0] > 0 && rgba[1] == 0 && rgba[3] == 255, "positioned DOM text uses local red color");
    ++ink;
   }
  }
  return ink;
 };
 const unsigned initial = render(0);
 check(initial > 0, "initial positioned DOM text paints");
 const unsigned updated = render(.15);
 check(updated > initial, "textContent update paints additional text");
 const auto updatedFrame = frame;
 check(render(.25) == 0, "hidden positioned DOM text leaves the background intact");
 check(render(.35) == updated && frame == updatedFrame, "show restores the updated text");
 const unsigned smaller = render(.45);
 check(smaller > 0 && smaller < initial, "inline CSS font shorthand updates rasterized glyph size");
}

static void checkTransformedText() {
 const char* path = "work/content-host/web-dom-text-transform-check.lsw";
 writeWebFixture(path, R"JSON({"version":1,"type":"web","title":"Transformed DOM text",
   "width":320,"height":180,"assets":[],"web":{
   "html":"<style>body { background: blue; } #parent { position: absolute; left: 72px; top: 56px; width: 22px; height: 24px; transform-origin: left top; } #label { position: absolute; left: 4px; top: 6px; box-sizing: border-box; width: 36px; height: 20px; border: 2px solid transparent; white-space: nowrap; color: red; font: 8px/10px monospace; transform-origin: right bottom; transform: rotate(90deg); } @keyframes travel { from { transform: translateX(0px); } to { transform: translateX(20px); } }</style><body><div id='outer'><div id='parent'><div id='label'>MMM</div></div></div></body>",
   "properties":{},"scripts":[{"name":"transform.js","source":"const label=document.getElementById('label'); const parent=document.getElementById('parent'); const outer=document.getElementById('outer'); function checkRect(x,y,width,height){ const rect=label.getBoundingClientRect(); const expected=[x,y,width,height]; if(![rect.x,rect.y,rect.width,rect.height].every((value,i)=>Math.abs(value-expected[i])<1e-8))throw Error('Transformed text DOMRect disagrees with rendered bounds'); } checkRect(112,46,20,36); setTimeout(()=>{ label.style.transform='none'; },100); setTimeout(()=>{ label.style.transform='translateX(8px)'; parent.style.transform='rotate(90deg)'; parent.style.overflowX='clip'; },200); setTimeout(()=>{ label.style.transform='none'; parent.style.transform='none'; parent.style.overflowX='visible'; label.style.animation='travel 200ms linear forwards'; },300); setTimeout(()=>checkRect(86,62,36,20),400); setTimeout(()=>{ outer.setAttribute('style','position:absolute;left:62px;top:38px;width:100px;height:80px'); parent.style.position='static'; parent.style.left='auto'; parent.style.top='auto'; parent.style.border='2px solid transparent'; parent.style.transform='translate(8px,16px)'; label.style.animation='none'; label.style.position='fixed'; checkRect(76,62,36,20); },500);"}]}})JSON");

 liveshell_content::Engine engine;
 std::string error;
 check(engine.load(path, error), error);
 using Frame = std::vector<uint8_t>;
 Frame frame(320 * 180 * 4);
 const auto render = [&](double time) {
  check(engine.render(frame.data(), time, error), error);
 };
 render(0);
 const Frame rotated = frame;
 render(.15);
 const Frame baseline = frame;
 render(.25);

 const auto pixelAt = [](auto& image, int x, int y) { return image.data() + (y * 320 + x) * 4; };
 Frame expectedRotation(frame.size());
 for (size_t i = 0; i < frame.size(); i += 4) {
  expectedRotation[i + 2] = expectedRotation[i + 3] = 255;
 }
 Frame expectedClipped = expectedRotation;
 Frame expectedMidpoint = expectedRotation;
 unsigned kept = 0, clipped = 0;
 for (int y = 0; y < 180; ++y) {
  for (int x = 0; x < 320; ++x) {
   const auto* pixel = pixelAt(baseline, x, y);
   if (pixel[0] == 0 && pixel[1] == 0 && pixel[2] == 255 && pixel[3] == 255) continue;
   check(x >= 78 && x < 102 && y >= 64 && y < 74 && pixel[0] > 0 && pixel[1] == 0,
         "removing the transform restores the untransformed text position");
   // The label's border-box bottom right is (112, 82). A clockwise quarter
   // turn maps pixel centers, so the destination x index includes a -1.
   std::copy_n(pixel, 4, pixelAt(expectedRotation, 112 + 82 - y - 1, 82 + x - 112));
   std::copy_n(pixel, 4, pixelAt(expectedMidpoint, x + 10, y));
   // Clip the translated label in the parent's coordinates, then rotate the
   // visible pixels around the parent's top left at (72, 56).
   const int translatedX = x + 8;
   if (translatedX >= 94) {
    ++clipped;
    continue;
   }
   std::copy_n(pixel, 4, pixelAt(expectedClipped, 72 + 56 - y - 1, 56 + translatedX - 72));
   ++kept;
  }
 }
 check(kept > 0 && clipped > 0, "ancestor clip intersects the translated text");
 check(rotated == expectedRotation, "CSS rotation uses the text element's border-box origin");
 check(frame == expectedClipped, "child translation and ancestor rotation keep the ancestor's overflow clip");
 render(.35);
 check(frame == baseline, "text transform animation starts at its first keyframe");
 render(.45);
 check(frame == expectedMidpoint, "text transform animation interpolates the midpoint");
 render(.55);
 check(frame == baseline, "fixed text uses its transformed static ancestor's padding box");
}

int main(){
 const std::string script=R"JS(
function assert(ok,why){if(!ok)throw Error(why);}
const ctx=document.getElementById('c').getContext('2d');ctx.font='8px monospace';
assert(typeof __ls_web_console==='undefined','console bridge is private');
console.warn('before');
try{throw Error('captured authored failure');}catch(error){console.error(error);}
console.warn('later warning must not mask error');
// Matrix uses these four ink extents to fit and center each cached glyph tile.
// Compare the public metrics against actual native pixels, not a duplicate
// font table or another implementation of the measurement algorithm.
for(const text of ['M',' j ','Ab09'])for(const align of ['start','center','end','left','right'])for(const baseline of ['alphabetic','top','middle']){
 ctx.clearRect(0,0,320,180);ctx.textAlign=align;ctx.textBaseline=baseline;
 const m=ctx.measureText(text);ctx.fillStyle='white';ctx.fillText(text,80,40);
 const pixels=ctx.getImageData(40,24,80,40).data;let left=320,right=0,top=180,bottom=0;
 for(let y=0;y<40;y++)for(let x=0;x<80;x++)if(pixels[(y*80+x)*4+3]){left=Math.min(left,x+40);right=Math.max(right,x+41);top=Math.min(top,y+24);bottom=Math.max(bottom,y+25);}
 assert(m.width===text.length*8,'advance unchanged');
 assert(m.actualBoundingBoxLeft===80-left&&m.actualBoundingBoxRight===right-80&&m.actualBoundingBoxAscent===40-top&&m.actualBoundingBoxDescent===bottom-40,'state-relative actual bitmap bounds');
}
ctx.textAlign='center';ctx.textBaseline='top';
for(const text of ['', '   ']){const m=ctx.measureText(text);assert(m.actualBoundingBoxLeft===0&&m.actualBoundingBoxRight===0&&m.actualBoundingBoxAscent===0&&m.actualBoundingBoxDescent===0,'blank has no ink');}
const original=ctx.measureText('M');ctx.save();ctx.font='16px monospace';ctx.textAlign='right';ctx.textBaseline='middle';ctx.restore();
assert(JSON.stringify(ctx.measureText('M'))===JSON.stringify(original),'save/restore restores metric state');
ctx.scale(2,3);assert(JSON.stringify(ctx.measureText('M'))===JSON.stringify(original),'metrics independent of current transform');ctx.resetTransform();
// Exercise the shipped setter/parser through real QuickJS and native text
// commands. Prefix acceptance changes size extraction, not the bitmap face.
ctx.textAlign='left';ctx.textBaseline='alphabetic';
function textFrame(font){
 ctx.font=font;ctx.clearRect(0,0,320,180);ctx.fillStyle='white';ctx.fillText('Mj',64,64);
 return {metrics:JSON.stringify(ctx.measureText('Mj')),pixels:ctx.getImageData(60,44,40,24).data};
}
const plain=textFrame('16px monospace');
const shorthands=['bold 16px monospace','400 16px monospace','italic bold 16px monospace',
 'bold italic 16px monospace','oblique 400 16px "Quoted Family", monospace',
 '400 oblique 16px \'Quoted Family\', monospace','normal normal 16px serif',
 '16PX Consolas, Menlo, monospace','16px Times New Roman, serif'];
for(const font of shorthands){
 const actual=textFrame(font);assert(actual.metrics===plain.metrics,'shorthand metrics use 16px: '+font);
 assert(actual.pixels.length===plain.pixels.length,'pixel extent');
 for(let i=0;i<plain.pixels.length;i++)assert(actual.pixels[i]===plain.pixels[i],'shorthand keeps same bitmap pixels: '+font);
}
ctx.font='400 16px monospace';
const invalid=['16px','400 monospace','16pt monospace','16px/2 monospace',
 'italic italic 16px monospace','bold 400 16px monospace','16px "unterminated',
 '16px monospace,','16px inherit','16px mono\nspace','16px mono\tspace',
 '16px mono\0space','16px "bad\\escape"','16px '+ 'a'.repeat(256),
 '16px a,b,c,d,e,f,g,h,i'];
for(const font of invalid){ctx.font=font;assert(ctx.font==='400 16px monospace','invalid font retains accepted value');assert(ctx.measureText('Mj').width===32,'invalid font retains 16px metrics');}
ctx.save();ctx.font='italic 24px "Other Family"';ctx.restore();
assert(ctx.font==='400 16px monospace'&&ctx.measureText('Mj').width===32,'shorthand font save/restore');
ctx.__fontPx=1024;assert(ctx.measureText('Mj').width===32,'writable lookalike cache cannot bypass per-call validation');
ctx.font='999px monospace';assert(ctx.measureText('M').width===256,'font raster size retains 256px cap');
ctx.font='12px consolas, Menlo, monospace';assert(ctx.measureText('M').width===12,'saved Matrix default font syntax');
ctx.font='.5px monospace';assert(ctx.measureText('M').width===.5,'positive fractional pixel size');
ctx.font='8px monospace';ctx.textBaseline='alphabetic';ctx.textAlign='center';
const natural=ctx.measureText('MM').width;
for(const alignment of ['left','center','right']){
 ctx.textAlign=alignment;ctx.clearRect(0,0,320,180);
 ctx.fillText('MM',80,40,8);
 const constrained=ctx.getImageData(64,28,32,16).data;
 ctx.clearRect(0,0,320,180);ctx.save();ctx.translate(80,0);ctx.scale(.5,1);
 ctx.fillText('MM',0,40);ctx.restore();
 const expected=ctx.getImageData(64,28,32,16).data;
 assert(expected.some((byte,i)=>i%4===3&&byte>0)&&constrained.every((byte,i)=>byte===expected[i]),
  'maxWidth condenses the bitmap around '+alignment);
}
assert(ctx.measureText('MM').width===natural,'drawing with maxWidth preserves natural metrics');
ctx.clearRect(0,0,320,180);ctx.globalCompositeOperation='copy';ctx.fillRect(4,4,1,1);
for(const limit of [0,-1,NaN,-Infinity,null])ctx.fillText('MM',80,40,limit);
assert(ctx.getImageData(4,4,1,1).data[3]===255,'invalid maximum width does not clear copy destination');
ctx.globalCompositeOperation='source-over';
// Leave a simple final frame so the host verifies successful load and render.
ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);
)JS";
 std::string escaped;
 for(char c:script){if(c=='"'||c=='\\')escaped+='\\';if(c=='\n')escaped+="\\n";else if(c=='\r')escaped+="\\r";else escaped+=c;}
 const std::string manifest="{\"version\":1,\"type\":\"web\",\"title\":\"Bitmap metrics\",\"width\":320,\"height\":180,\"assets\":[],\"web\":{\"html\":\"<canvas id='c' width='320' height='180'></canvas>\",\"properties\":{},\"scripts\":[{\"name\":\"metrics.js\",\"source\":\""+escaped+"\"}]}}";
 const char* path="work/content-host/web-text-check.lsw";
 writeWebFixture(path, manifest);
 liveshell_content::Engine engine;std::string error;check(engine.load(path,error),error);std::array<uint8_t,320*180*4> frame{};check(engine.render(frame.data(),0,error),error);
 check(engine.diagnostics().find("Web console error: ")==0&&
       engine.diagnostics().find("captured authored failure")!=std::string::npos&&
       engine.diagnostics().find("metrics.js")!=std::string::npos&&
       engine.diagnostics().find('\n')==std::string::npos,"bounded console error is available even after catch");
 for(size_t i=0;i<frame.size();i+=4)check(frame[i]==0&&frame[i+1]==0&&frame[i+2]==255&&frame[i+3]==255,"final blue frame");
 checkPositionedText();
 checkTransformedText();
 std::puts("Web bitmap ink metrics/state and positioned DOM text PASS cases=45 shorthand_bitmaps=9 invalid_fonts=15");
}
