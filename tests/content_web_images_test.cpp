// Web image bundle -> JavaScript host -> native Canvas2D pipeline checks.
#include "../src/liveshell_content.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

using Frame = std::array<uint8_t, 320 * 180 * 4>;
static void check(bool ok, const std::string& why) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why.c_str()); std::exit(1); }
}
static std::string quote(const std::string& text) {
    std::string result = "\"";
    const char hex[] = "0123456789abcdef";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') { result += '\\'; result += char(c); }
        else if (c < 32) { result += "\\u00"; result += hex[c >> 4]; result += hex[c & 15]; }
        else result += char(c);
    }
    return result + '"';
}
static const std::string resource = R"({"name":"images/tiles.png","asset":"webimage/tiles","width":4,"height":2})";
static const std::string canvas = "<canvas id='c' width='320' height='180'></canvas>";
static std::string manifest(const std::string& script, const std::string& html = canvas,
                            const std::string& fields = "\"entry\":\"pages/main.html\",\"images\":[" + resource + "],",
                            int version = 9, const std::string& asset = "webimage/tiles") {
    return "{\"version\":" + std::to_string(version) +
        ",\"type\":\"web\",\"title\":\"Web images fixture\",\"width\":320,\"height\":180,"
        "\"assets\":[{\"name\":" + quote(asset) + ",\"offset\":0,\"length\":8,\"width\":2,\"height\":1}],\"web\":{" +
        fields + "\"html\":" + quote(html) + ",\"properties\":{},\"scripts\":[{\"name\":\"test.js\",\"source\":" + quote(script) + "}]}}";
}
static std::string bundle(const std::string& json, const char* path = "work/content-host/web-images-check.lsw") {
    FILE* file = std::fopen(path, "wb"); check(file != nullptr, "fixture file");
    check(std::fwrite("LSWALL01", 1, 8, file) == 8, "fixture magic");
    const uint32_t size = static_cast<uint32_t>(json.size());
    for (int i = 0; i < 4; ++i) std::fputc((size >> (i * 8)) & 255, file);
    check(std::fwrite(json.data(), 1, json.size(), file) == json.size(), "fixture manifest");
    const uint8_t rgba[] = {255, 0, 0, 255, 0, 0, 255, 255};
    check(std::fwrite(rgba, 1, sizeof(rgba), file) == sizeof(rgba), "fixture pixels");
    check(std::fclose(file) == 0, "fixture close"); return path;
}
static std::string changed(std::string text, const std::string& before, const std::string& after) {
    const auto at = text.find(before); check(at != std::string::npos, "fixture replacement");
    text.replace(at, before.size(), after); return text;
}
static void solid(const Frame& pixels, int r, int g, int b) {
    for (size_t i = 0; i < pixels.size(); i += 4)
        if (pixels[i] != r || pixels[i + 1] != g || pixels[i + 2] != b || pixels[i + 3] != 255) {
            std::fprintf(stderr, "FAIL: pixel %zu is %d,%d,%d,%d, expected %d,%d,%d,255\n",
                         i / 4, pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3], r, g, b);
            std::exit(1);
        }
}
int main(int argc, char** argv) {
    liveshell_content::Engine engine; std::string error; Frame pixels{};
    const auto sample = [&](int r, int g, int b) {
        check(engine.render(pixels.data(), 0, error), error); solid(pixels, r, g, b);
    };
    if (argc == 2) {
        check(engine.load(argv[1], error), error); sample(0, 0, 255);
        const Frame first = pixels;
        check(engine.render(pixels.data(), .6, error), error);
        check(pixels != first && pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 255, "authored web image animates over cropped blue background");
        std::puts("Authored PNG -> importer -> native web image pipeline and animation checks passed."); return 0;
    }
    check(!engine.setWebPointer(.5, .5), "unloaded Web engine rejects pointer input");
    const auto strokeScript = R"JS(
const ctx=document.getElementById('c').getContext('2d');
ctx.fillStyle='black';ctx.fillRect(0,0,320,180);
ctx.lineWidth=2;ctx.strokeStyle='white';ctx.setLineDash([4,4]);
const path=new Path2D();path.moveTo(4,16);path.lineTo(28,16);
if(!ctx.isPointInStroke(path,5,16)||ctx.isPointInStroke(path,9,16))throw Error('dashed path hit');
ctx.stroke(path);
ctx.beginPath();ctx.moveTo(4,24);ctx.lineTo(28,24);
ctx.strokeRect(4,32,24,0);
ctx.lineDashOffset=2;
if(!ctx.isPointInStroke(5,24)||ctx.isPointInStroke(7,24))throw Error('shifted default path hit');
ctx.stroke();
ctx.setLineDash([]);ctx.lineDashOffset=0;
ctx.strokeRect(40,8,-12,12);
)JS";
    check(engine.load(bundle(manifest(strokeScript)), error), error);
    check(engine.render(pixels.data(), 0, error), error);
    const auto strokePixel = [&](int x, int y, int shade) {
        const auto at = (std::size_t(y)*320+x)*4;
        check(pixels[at]==shade && pixels[at+1]==shade && pixels[at+2]==shade && pixels[at+3]==255,
            "unexpected stroke pixel at " + std::to_string(x) + "," + std::to_string(y));
    };
    strokePixel(5,16,255);strokePixel(9,16,0);
    strokePixel(5,32,255);strokePixel(9,32,0);
    strokePixel(5,24,255);strokePixel(7,24,0);strokePixel(10,24,255);
    strokePixel(28,13,255);strokePixel(39,13,255);strokePixel(34,14,0);

    const auto pointerScript = R"JS(
const canvas=document.getElementById('c'), ctx=canvas.getContext('2d');
function fill(color){ctx.fillStyle=color;ctx.fillRect(0,0,320,180);}
fill('black');
window.addEventListener('mousemove',event=>{
 if(event.target!==canvas||event.clientY!==90)throw Error('unexpected mouse target or height');
 if(event.isTrusted===(event.clientX===160))throw Error('incorrect pointer trust');
 fill(event.clientX===240?'#00ff00':event.clientX===80?'#0000ff':'#ff0000');
});
)JS";
    check(engine.load(bundle(manifest(pointerScript)), error), error);
    sample(255, 0, 0);
    check(engine.setWebPlayback(true, 30, error), error);
    check(engine.setWebPointer(.25, .5) && engine.setWebPointer(.75, .5), "queued pointer samples");
    check(!engine.setWebPointer(std::numeric_limits<double>::quiet_NaN(), .5) &&
          !engine.setWebPointer(.75, 1.01), "invalid samples leave the queued position intact");
    sample(255, 0, 0);
    check(engine.setWebPlayback(false, 30, error), error);
    sample(0, 255, 0);
    check(engine.setWebPointer(.25, .5), "queued next position");
    sample(0, 0, 255);
    check(engine.setWebPointer(.75, .5), "queued position before reload");
    check(engine.load(bundle(manifest(pointerScript)), error), error);
    sample(255, 0, 0);

    const auto transformedPointer = manifest(R"JS(
const base=document.getElementById('c'), moved=document.getElementById('moved');
const context=base.getContext('2d');
window.addEventListener('mousemove',event=>{
 if(event.target!==moved&&event.target!==base)throw Error('unexpected transformed pointer target');
 context.fillStyle=event.target===moved?'#00ff00':'blue';
 context.fillRect(0,0,320,180);
});
)JS",canvas+
       "<div style='position:absolute;left:100px;top:40px;width:40px;height:40px;overflow:hidden;"
       "transform-origin:0 0;transform:rotate(90deg)'>"
       "<canvas id='moved' width='40' height='20' style='position:absolute;left:20px;top:10px'></canvas></div>");
    check(engine.load(bundle(transformedPointer, "work/content-host/web-mouse-transform-check.lsw"), error), error);
    sample(0, 0, 255);
    check(engine.setWebPointer(.25, 70.0/180), "pointer inside the visible transformed canvas");
    sample(0, 255, 0);
    check(engine.setWebPointer(.25, .5), "pointer inside the quad beyond its ancestor clip");
    sample(0, 0, 255);
    check(engine.setWebPointer(130.0/320, 60.0/180), "pointer at the old layout coordinates");
    sample(0, 0, 255);

    const auto audioScript = R"JS(
const ctx=document.getElementById('c').getContext('2d');
wallpaperRegisterAudioListener(bins=>{
 if(!Array.isArray(bins)||bins.length!==128)throw Error('incorrect audio spectrum array');
 ctx.fillStyle=bins[0]>.5?'red':bins[70]>.5?'blue':'black';
 ctx.fillRect(0,0,320,180);
});
)JS";
    liveshell_content::Engine unloaded;
    liveshell_web_audio::Spectrum left{},right{},invalidSpectrum{};
    left[0]=.75f;right[70]=.875f;invalidSpectrum[10]=std::numeric_limits<float>::quiet_NaN();
    check(!unloaded.setWebAudioSpectrum(left), "unloaded Web engine rejects audio");
    check(engine.load(bundle(manifest(audioScript)), error), error);
    sample(0, 0, 0);
    check(engine.setWebPlayback(true, 30, error), error);
    check(engine.setWebAudioSpectrum(left)&&engine.setWebAudioSpectrum(right), "replace pending Web spectrum");
    check(!engine.setWebAudioSpectrum(invalidSpectrum), "invalid native audio preserves the pending sample");
    sample(0, 0, 0);
    check(engine.setWebPlayback(false, 30, error), error);
    sample(0, 0, 255);
    check(engine.setWebAudioSpectrum(left), "queue a new stereo sample");
    sample(255, 0, 0);
    check(engine.setWebAudioSpectrum(right), "queue sample before reload");
    check(engine.load(bundle(manifest(audioScript)), error), error);
    sample(0, 0, 0);

    const std::string setup = R"JS(
function assert(ok,why){if(!ok)throw Error(why);}
var c=document.getElementById('c'),ctx=c.getContext('2d');ctx.imageSmoothingEnabled=false;
)JS";
    const auto transforms = setup + R"JS(
const coefficients=m=>[m.a,m.b,m.c,m.d,m.e,m.f].join();
const initial=ctx.getTransform();
assert(initial instanceof DOMMatrix&&initial.isIdentity&&initial.is2D,'initial DOMMatrix');
assert(initial.m33===1&&initial.m44===1&&initial.m31===0,'2D matrix has 4D identity components');
const identity3D=new DOMMatrix([1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]);
assert(identity3D.isIdentity&&!identity3D.is2D,'16 coefficients construct a 3D matrix');
const promoted=ctx.getTransform();promoted.m13=2;promoted.m13=0;
assert(promoted.isIdentity&&!promoted.is2D&&ctx.getTransform().is2D,'3D matrix mutation is detached');
ctx.setTransform({a:2,e:3,f:2});
ctx.save();
ctx.transform(0,1,-1,0,3,4);
const snapshot=ctx.getTransform();
assert(coefficients(snapshot)==='0,1,-2,0,9,6'&&!snapshot.isIdentity,'postmultiplied matrix');
assert(ctx.getTransform()!==snapshot&&initial.isIdentity,'matrix values are detached snapshots');
snapshot.a=5;snapshot.m41=8;
assert(snapshot.m11===5&&snapshot.e===8,'matrix aliases share writable values');
assert(coefficients(ctx.getTransform())==='0,1,-2,0,9,6','matrix writes stay detached');
ctx.fillStyle='red';ctx.fillRect(0,0,1,1);
ctx.restore();
assert(coefficients(ctx.getTransform())==='2,0,0,1,3,2','restored matrix');
ctx.fillStyle='blue';ctx.fillRect(0,0,1,1);
assert(ctx.getImageData(7,6,2,1).data.join()==='255,0,0,255,255,0,0,255','postmultiplied transform');
assert(ctx.getImageData(3,2,2,1).data.join()==='0,0,255,255,0,0,255,255','restored transform');
ctx.setTransform(snapshot);
assert(coefficients(ctx.getTransform())==='5,1,-2,0,8,6','accept a returned DOMMatrix');
ctx.resetTransform();
assert(ctx.getTransform().isIdentity,'explicit matrix reset');
ctx.translate(11,12);ctx.scale(2,3);ctx.rotate(Math.PI/2);
const rotated=ctx.getTransform();
assert(Math.abs(rotated.a)<1e-12&&rotated.b===3&&rotated.c===-2&&Math.abs(rotated.d)<1e-12&&
       rotated.e===11&&rotated.f===12,'translate scale rotate matrix');
c.width=c.width;
assert(ctx.getTransform().isIdentity,'resizing resets matrix');
ctx.fillStyle='blue';ctx.fillRect(0,0,c.width,c.height);
)JS";
    check(engine.load(bundle(manifest(transforms)), error), error);
    sample(0, 0, 255);
    const auto matrixGeometry = setup + R"JS(
const coefficients=m=>[m.a,m.b,m.c,m.d,m.e,m.f].join();
ctx.setTransform(2,0,0,4,8,20);
const matrix=ctx.getTransform();
const other={a:3,d:2,m42:1};
const product=matrix.multiply(other);
assert(product instanceof DOMMatrix&&product!==matrix&&product.is2D,'detached matrix product');
assert(coefficients(product)==='6,0,0,8,8,24','matrix postmultiplication');
assert(coefficients(matrix)==='2,0,0,4,8,20','matrix product leaves receiver alone');
assert(matrix.preMultiplySelf(other)===matrix&&coefficients(matrix)==='6,0,0,8,24,41','matrix premultiplication');
assert(matrix.multiplySelf(matrix)===matrix&&coefficients(matrix)==='36,0,0,64,168,369','self multiplication');
assert(coefficients(ctx.getTransform())==='2,0,0,4,8,20','matrix ops leave Canvas transform alone');
try{matrix.multiplySelf({a:2,m11:3});throw Error('accepted conflicting matrix aliases');}
catch(error){assert(error.name==='TypeError','conflicting aliases raise TypeError');}
assert(coefficients(matrix)==='36,0,0,64,168,369','failed multiply leaves receiver alone');
const source=ctx.getTransform();
const inverted=source.inverse();
assert(inverted.is2D&&coefficients(inverted)==='0.5,0,0,0.25,-4,-5','affine inverse');
assert(source.multiply(inverted).isIdentity,'matrix times inverse');
assert(source.invertSelf()===source&&coefficients(source)===coefficients(inverted),'invertSelf return');
const affine=new DOMMatrix([0,2,-4,0,8,20]);
const projected=affine.transformPoint({x:3,y:2});
const roundtrip=affine.inverse().transformPoint(projected);
assert(projected.x===0&&projected.y===26&&roundtrip.x===3&&roundtrip.y===2,'inverse Canvas point mapping');
const singular=new DOMMatrix([1,2,2,4,5,6]);
assert(singular.invertSelf()===singular&&!singular.is2D&&singular.toFloat64Array().every(Number.isNaN),'singular inverse');
const vector=product.transformPoint({x:2,y:3,z:5,w:2});
assert(vector instanceof DOMPoint&&[vector.x,vector.y,vector.z,vector.w].join()==='28,72,5,2','homogeneous 2D point transform');
const spatial=new DOMMatrix([0,1,0,0,1,0,0,0,0,0,2,0,7,8,9,1]);
const point=spatial.multiply({m43:3}).transformPoint(new DOMPoint(1,2,3));
assert([point.x,point.y,point.z,point.w].join()==='9,9,21,1','spatial point and multiplication');
const copy=DOMMatrix.fromMatrix(spatial);
assert(copy instanceof DOMMatrix&&copy!==spatial&&!copy.is2D&&copy.toFloat64Array().join()===spatial.toFloat64Array().join(),'clone a spatial DOMMatrix');
copy.m43=4;assert(spatial.m43===9,'matrix clone is detached');
const dictionary=DOMMatrix.fromMatrix({a:'2',m11:2,d:3,m42:7});
assert(dictionary.is2D&&coefficients(dictionary)==='2,0,0,3,0,7','coerce affine dictionary and resolve aliases');
assert(DOMMatrix.fromMatrix().isIdentity&&DOMMatrix.fromMatrix(null).is2D,'default matrix dictionary');
const explicit3D=DOMMatrix.fromMatrix({is2D:false});
assert(explicit3D.isIdentity&&!explicit3D.is2D,'retain an explicit 3D identity');
for(const invalid of [{a:2,m11:3},{is2D:true,m43:1},2]){
 try{DOMMatrix.fromMatrix(invalid);throw Error('accepted an invalid matrix dictionary');}
 catch(error){assert(error instanceof TypeError,'invalid matrix dictionary raises TypeError');}
}
const input=new DOMPoint(2,3,5,2);
input.x='4';assert(input.x===4,'point assignment coerces to a number');
const transformed=input.matrixTransform({a:2,d:3,m42:7});
assert(transformed instanceof DOMPoint&&transformed!==input&&[transformed.x,transformed.y,transformed.z,transformed.w].join()==='8,23,5,2','point-side homogeneous transform');
const identityPoint=input.matrixTransform();
assert(identityPoint!==input&&identityPoint.x===4&&identityPoint.z===5&&identityPoint.w===2,'default point-side matrix');
const spatialPoint=new DOMPoint(1,2,3).matrixTransform(spatial);
assert([spatialPoint.x,spatialPoint.y,spatialPoint.z,spatialPoint.w].join()==='9,9,15,1','point-side spatial matrix');
const nonFinite=new DOMPoint(Infinity,2).matrixTransform();
assert(nonFinite.x===Infinity&&Number.isNaN(nonFinite.y)&&nonFinite.z===0&&nonFinite.w===1,'non-finite affine point');
try{DOMPoint.prototype.matrixTransform.call({x:1});throw Error('accepted an invalid point receiver');}
catch(error){assert(error instanceof TypeError,'invalid point receiver raises TypeError');}
assert(!spatial.inverse().is2D&&spatial.multiply(spatial.inverse()).isIdentity,'spatial inverse');
const floats=product.toFloat32Array(),doubles=product.toFloat64Array();
assert(floats instanceof Float32Array&&doubles instanceof Float64Array&&floats.join()==='6,0,0,0,0,8,0,0,0,0,1,0,8,24,0,1','column-major matrix arrays');
doubles[0]=99;
assert(product.a===6,'matrix array is a detached copy');
const placement=new DOMMatrix().translateSelf(20,25).scale(2,3);
assert(coefficients(placement)==='2,0,0,3,20,25','numeric translation and scale');
ctx.setTransform(placement);ctx.fillStyle='red';ctx.fillRect(1,2,4,3);
const quarterTurn=new DOMMatrix().translate(80,50).rotateSelf(90);
assert(coefficients(quarterTurn)==='0,1,-1,0,80,50','exact Canvas quarter turn');
ctx.setTransform(quarterTurn);ctx.fillStyle='blue';ctx.fillRect(0,0,4,6);
assert(ctx.getImageData(23,32,1,1).data.join()==='255,0,0,255','composed affine paint location');
assert(ctx.getImageData(75,51,1,1).data.join()==='0,0,255,255','rotated paint location');
const vectorTurn=new DOMMatrix().rotateFromVector(0,-1);
assert(coefficients(vectorTurn)==='0,-1,1,0,0,0','vector-to-angle quarter turn');
const pointScaled=new DOMPoint(2,3,4).matrixTransform(new DOMMatrix().scale3d(2));
assert(pointScaled.x===4&&pointScaled.y===6&&pointScaled.z===8,'uniform scale in all numeric dimensions');
assert(coefficients(new DOMMatrix().scaleNonUniform(2,3))==='2,0,0,3,0,0','non-uniform affine scale');
const axisTurn=new DOMMatrix().rotateAxisAngle(0,0,4,90);
assert(axisTurn.is2D&&coefficients(axisTurn)==='0,1,-1,0,0,0','Z-axis rotation remains affine');
const axisPoint=new DOMMatrix().rotateAxisAngleSelf(0,1,0,90).transformPoint({x:1});
assert(axisPoint.x===0&&axisPoint.y===0&&axisPoint.z===-1,'axis-angle rotates numeric points');
const floatInput=new Float32Array([2,0,0,3,4,5]);
const floatMatrix=DOMMatrix.fromFloat32Array(floatInput);floatInput[0]=9;
assert(coefficients(floatMatrix)==='2,0,0,3,4,5','matrix factory copies typed input');
const doubleMatrix=DOMMatrix.fromFloat64Array(spatial.toFloat64Array());
assert(!doubleMatrix.is2D&&doubleMatrix.toFloat64Array().join()===spatial.toFloat64Array().join(),'matrix factory preserves spatial entries');
ctx.resetTransform();ctx.fillStyle='blue';ctx.fillRect(0,0,c.width,c.height);
)JS";
    check(engine.load(bundle(manifest(matrixGeometry)), error), error);
    sample(0, 0, 255);
    const std::string baseline = setup + R"JS(
assert(atob(' Z h = \t=')==='f' && btoa('\0\x01\xff')==='AAH/','embedded Base64 helpers');
try{atob('Zg=');throw Error('admitted malformed Base64');}catch(e){assert(e instanceof DOMException&&e.name==='InvalidCharacterError','Base64 exception');}
var img=document.getElementById('preload'),order=[];
assert(img instanceof Image && img instanceof HTMLImageElement,'HTML image type');
assert(typeof img.getContext==='undefined','Image must be independent of Canvas');
assert(document.images.length===1 && document.querySelectorAll('canvas').length===1,'DOM collections');
assert(!img.complete && img.naturalWidth===0 && img.currentSrc==='','image load must be queued');
assert(img.src==='file:///wallpaper/images/tiles.png','entry configured before HTML src');
document.addEventListener('DOMContentLoaded',function(){order.push('dom');assert(!img.complete,'DOMContentLoaded before image');});
img.onload=function(){order.push('image');assert(order.join(',')==='dom,image','DOM before image.onload');};
window.onload=function(){
 order.push('window');assert(order.join(',')==='dom,image,window','window load ordering');
 assert(img.naturalWidth===4 && img.naturalHeight===2,'original natural size');
 assert(img.width===99 && img.height===77,'HTML element dimensions');
 assert(img.complete && img.currentSrc===img.src,'loaded image state');
 ctx.drawImage(img,2,0,2,2,0,0,320,180);
};
)JS";
    const auto good = manifest(baseline, canvas + "<img id='preload' src='../images/tiles.png' width='99' height='77'>");
    check(engine.load(bundle(good), error), error); sample(0, 0, 255);

    const auto patterns = manifest(setup + R"JS(
const red='255,0,0,255', blue='0,0,255,255', clear='0,0,0,0';
function pixel(x,y,expected,label){
 const actual=ctx.getImageData(x,y,1,1).data.join();
 assert(actual===expected,label+' at '+x+','+y+': '+actual+' (expected '+expected+')');
}
const source=document.createElement('canvas');source.width=2;source.height=1;
const paint=source.getContext('2d');
paint.fillStyle='red';paint.fillRect(0,0,1,1);
paint.fillStyle='blue';paint.fillRect(1,0,1,1);
const repeat=ctx.createPattern(source), horizontal=ctx.createPattern(source,'repeat-x');
const vertical=ctx.createPattern(source,'repeat-y'), single=ctx.createPattern(source,'no-repeat');
paint.fillStyle='lime';paint.fillRect(0,0,2,1);
ctx.fillStyle=repeat;ctx.fillRect(0,0,4,2);
pixel(2,1,red,'repeat after source redraw');pixel(3,1,blue,'repeat after source redraw');
source.width=1;source.height=2;
for(const [pattern,x,y,outsideX,outsideY] of [
 [horizontal,2,0,false,true],[vertical,0,1,true,false],[single,0,0,true,true]
]){
 ctx.clearRect(0,0,4,2);ctx.fillStyle=pattern;ctx.fillRect(0,0,4,2);
 pixel(x,y,red,'pattern retains the source pixels and dimensions after resize');
 pixel(x+1,y,blue,'pattern retains the second texel after resize');
 if(outsideX)pixel(2,y,clear,'pattern does not repeat on x');
 if(outsideY)pixel(x,1,clear,'pattern does not repeat on y');
}

ctx.clearRect(0,0,4,2);ctx.fillStyle='red';ctx.fillRect(0,0,1,1);
const self=ctx.createPattern(c,'no-repeat');
ctx.fillStyle='blue';ctx.fillRect(0,0,1,1);
self.setTransform({e:6});ctx.fillStyle=self;ctx.fillRect(6,0,2,1);
pixel(0,0,blue,'self-source now has different pixels');
pixel(6,0,red,'self-source pattern has independent pixels');
pixel(7,0,clear,'self-source pattern retains transparent pixels');

single.setTransform({e:1,f:1});
ctx.setTransform(2,0,0,1,10,4);
const path=new Path2D();path.rect(0,0,4,3);
ctx.fillStyle=single;ctx.fill(path);ctx.resetTransform();
pixel(11,5,clear,'pattern translation follows the current transform');
pixel(12,4,clear,'pattern y translation');
pixel(12,5,red,'transformed path fill starts at the first texel');
pixel(13,5,red,'current transform scales the pattern');
pixel(14,5,blue,'transformed path fill reaches the second texel');
pixel(16,5,clear,'transformed pattern stops at the tile edge');

source.width=2;source.height=1;
paint.fillStyle='red';paint.fillRect(0,0,1,1);
paint.putImageData(new ImageData(new Uint8ClampedArray([0,0,255,0]),1),1,0);
const filtered=ctx.createPattern(source,'repeat');
filtered.setTransform({e:20.5});
ctx.imageSmoothingEnabled=true;ctx.fillStyle=filtered;ctx.fillRect(18,0,6,1);
for(const x of [18,20,22]){
 const [r,g,b,a]=ctx.getImageData(x,0,1,1).data;
 assert(r===255&&g===0&&b===0&&Math.abs(a-128)<=1,'filtered repeat seam at '+x+': '+[r,g,b,a]);
}
ctx.imageSmoothingEnabled=false;

const image=document.getElementById('preload');
window.onload=function(){
 ctx.fillStyle=ctx.createPattern(image,'repeat');ctx.fillRect(0,10,6,5);
 pixel(1,11,red,'pattern upscales the asset to its natural image width');
 pixel(3,11,blue,'pattern uses natural dimensions instead of HTML element dimensions');
 pixel(4,12,red,'image pattern wraps at its natural width');
 ctx.fillStyle=ctx.createPattern(image,'no-repeat');ctx.fillStyle.setTransform({f:16});
 ctx.fillRect(0,16,6,3);
 pixel(3,17,blue,'last pixel within the natural image bounds');
 pixel(4,17,clear,'natural image width limits a nonrepeating pattern');
 pixel(3,18,clear,'natural image height limits a nonrepeating pattern');
 ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);
};
)JS", canvas + "<img id='preload' src='../images/tiles.png' width='99' height='77'>");
    check(engine.load(bundle(patterns), error), error); sample(0, 0, 255);

    const auto invalidImageRect = manifest(setup + R"JS(
const source=document.createElement('canvas');source.width=source.height=2;
const paint=source.getContext('2d');paint.fillStyle='red';paint.fillRect(0,0,2,2);
ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);ctx.globalCompositeOperation='copy';
for(const value of [NaN,Infinity,-Infinity]){
 ctx.drawImage(source,value,0,320,180);
 ctx.drawImage(source,0,value,2,2,0,0,320,180);
}
try{ctx.drawImage(source,Symbol(),0);throw Error('admitted a nonnumeric image argument');}
catch(error){assert(error.name==='TypeError','image coordinate conversion error must propagate');}
)JS");
    check(engine.load(bundle(invalidImageRect), error), error); sample(0, 0, 255);

    const auto imageData = manifest(setup + R"JS(
function expectError(name,callback){
 try{callback();}catch(e){assert(e.name===name,'expected '+name+', got '+e.name);return;}
 throw Error('expected '+name);
}
const blank=ctx.createImageData(-2,-1,{colorSpace:'srgb',pixelFormat:'rgba-unorm8'});
assert(blank instanceof ImageData&&blank.width===2&&blank.height===1,'create ImageData dimensions');
assert(blank.colorSpace==='srgb'&&blank.pixelFormat==='rgba-unorm8','default pixel representation');
assert(blank.data.every(value=>value===0),'transparent allocation');
blank.data.set([19,42,211,255,3,8,144,255]);
const clone=ctx.createImageData(blank);
assert(clone.data!==blank.data&&clone.data.every(value=>value===0),'blank copy of dimensions');
const storage=new Uint8ClampedArray([0,0,0,0,...blank.data,0,0,0,0]);
const view=storage.subarray(4,12),pixels=new ImageData(view,2);
assert(pixels.data===view&&pixels.height===1,'typed view and inferred height');
ctx.translate(30,40);
ctx.putImageData(pixels,1,1);
const read=ctx.getImageData(3,2,-2,-1);
assert(read instanceof ImageData&&read.width===2&&read.height===1,'negative rectangle readback');
assert(read.data.join()===blank.data.join(),'typed view writes only its pixels and ignores transform');
assert(ctx.getImageData(0,1,1,1).data.every(value=>value===0),'no write outside the view');
ctx.putImageData(pixels,-1,0);
const clipped=ctx.getImageData(-1,-1,3,3);
assert(clipped.data.slice(16,20).join()==='3,8,144,255','clipped write uses the second source pixel');
assert(clipped.data.slice(0,16).every(value=>value===0),'clipped read leaves transparent padding');
assert(clipped.data.slice(32,36).join()==='19,42,211,255','clipped read respects the destination row stride');
assert(ctx.getImageData(-2147483648,2147483647,4,4).data.every(value=>value===0),'extreme disjoint region is transparent');
expectError('TypeError',()=>ctx.createImageData({width:2,height:1}));
expectError('IndexSizeError',()=>ctx.createImageData(0,1));
expectError('IndexSizeError',()=>ctx.getImageData(0,0,0,1));
expectError('IndexSizeError',()=>new ImageData(view,2,2));
expectError('InvalidStateError',()=>new ImageData(new Uint8ClampedArray(3),1));
ctx.resetTransform();
ctx.fillStyle='#132ad3';ctx.fillRect(0,0,320,180);
)JS");
    check(engine.load(bundle(imageData), error), error); sample(19, 42, 211);

    const auto largeCanvas = manifest(setup + R"JS(
const offscreen=document.createElement('canvas');
offscreen.width=4000;
offscreen.height=4000;
const paint=offscreen.getContext('2d');
paint.fillStyle='#321456';
paint.fillRect(0,0,4000,4000);
assert(paint.getImageData(3999,3999,1,1).data.join() === '50,20,86,255','large opaque fill');
paint.clearRect(0,0,4000,4000);
assert(paint.getImageData(3999,3999,1,1).data[3]===0,'large clear');
paint.fillStyle='blue';
paint.fillRect(3999,3999,1,1);
assert(paint.getImageData(3999,3999,1,1).data.join() === '0,0,255,255','far-edge pixel');
const row=paint.getImageData(0,3999,4000,1);
assert(row.data[15998]===255,'wide ImageData read');
paint.putImageData(row,0,2000);
assert(paint.getImageData(3999,2000,1,1).data[2]===255,'wide ImageData write');
function rejectResize(change,description){
 let rejected=false;
 try{change();}catch(e){rejected=/memory\/dimension/.test(e.message);}
 assert(rejected,description);
}
rejectResize(()=>offscreen.width=4097,'canvas axis limit');
assert(offscreen.width===4000&&paint.getImageData(3999,3999,1,1).data[2]===255,'failed resize leaves surface intact');
const second=document.createElement('canvas');
second.width=4096;
rejectResize(()=>second.height=4096,'aggregate large canvas limit');
assert(second.height===150,'preserved height after aggregate limit');
ctx.drawImage(offscreen,3999,3999,1,1,0,0,320,180);
paint.globalAlpha=.5;
offscreen.width=64;
assert(offscreen.getContext('2d')===paint&&paint.globalAlpha===1,'canvas retains its context on resize');
assert(paint.getImageData(63,3999,1,1).data[3]===0,'resize clears pixels');
second.height=4096;
assert(second.width===4096&&second.height===4096,'shrinking returns large canvas budget');
)JS");
    check(engine.load(bundle(largeCanvas), error), error); sample(0, 0, 255);

    const std::string placedCanvas = R"HTML(
<style>
#matte { position:fixed; inset:0; background-image:url('../images/tiles.png'); background-repeat:no-repeat; background-position:center; background-size:100% 100%; }
#stack { isolation:isolate; mix-blend-mode:screen; }
#overlay { position:absolute; left:8px; top:9px; width:6px; height:2px; image-rendering:pixelated; mix-blend-mode:color; }
</style>
<canvas id='c' width='320' height='180'></canvas><canvas id='overlay' width='2' height='1'></canvas>
)HTML";
    const std::string placementScript = setup + R"JS(
ctx.fillStyle='#646464';ctx.fillRect(0,0,320,180);
var overlay=document.getElementById('overlay'),paint=overlay.getContext('2d');
paint.fillStyle='#f00';paint.fillRect(0,0,1,1);
paint.fillStyle='#0f0';paint.fillRect(1,0,1,1);
setTimeout(()=>{overlay.style.left='-1px';overlay.style.mixBlendMode='normal';},100);
setTimeout(()=>{overlay.style.imageRendering='auto';},150);
setTimeout(()=>{overlay.style.width='0px';},200);
)JS";
    check(engine.load(bundle(manifest(placementScript, placedCanvas)), error), error);
    const auto pixel = [&](int x, int y, std::array<uint8_t,4> expected) {
        const auto start = pixels.begin() + (y * 320 + x) * 4;
        check(std::equal(expected.begin(),expected.end(),start),
              "placed canvas pixel " + std::to_string(x) + ", " + std::to_string(y));
    };
    check(engine.render(pixels.data(),0,error),error);
    pixel(7,9,{100,100,100,255});
    pixel(8,9,{255,34,34,255});
    pixel(10,10,{255,34,34,255});
    pixel(11,10,{0,169,0,255});
    pixel(13,9,{0,169,0,255});
    pixel(14,9,{100,100,100,255});
    pixel(11,11,{100,100,100,255});
    check(engine.render(pixels.data(),.1,error),error);
    pixel(0,9,{255,0,0,255});
    pixel(1,9,{255,0,0,255});
    pixel(2,9,{0,255,0,255});
    pixel(4,9,{0,255,0,255});
    pixel(5,9,{100,100,100,255});
    pixel(8,9,{100,100,100,255});
    check(engine.render(pixels.data(),.15,error),error);
    pixel(1,9,{170,85,0,255});
    pixel(2,9,{85,170,0,255});
    check(engine.render(pixels.data(),.2,error),error);
    solid(pixels,100,100,100);

    const std::string fixedImage = R"HTML(
<style>
#panel { position:fixed; left:25%; right:25%; top:20%; height:60%;
         background-image:url('../images/tiles.png'); background-repeat:no-repeat; background-size:contain; }
#badge { position:absolute; left:85px; top:40px; width:4px; height:4px; }
</style>
<div id='panel'></div><canvas id='c' width='320' height='180'></canvas>
<canvas id='badge' width='4' height='4'></canvas>
)HTML";
    const std::string fixedScript = setup + R"JS(
ctx.fillStyle='#646464';ctx.fillRect(0,0,320,180);
const panel=document.getElementById('panel'),badge=document.getElementById('badge').getContext('2d');
badge.fillStyle='#0f0';badge.fillRect(0,0,4,4);
setTimeout(()=>{panel.style.backgroundPosition='center';},100);
setTimeout(()=>{panel.style.backgroundImage='url(../images/missing.png)';},200);
setTimeout(()=>{panel.style.backgroundImage='url(../images/tiles.png)';panel.style.transform='rotate(20deg)';},300);
)JS";
    check(engine.load(bundle(manifest(fixedScript,fixedImage)),error),error);
    check(engine.render(pixels.data(),0,error),error);
    pixel(79,36,{100,100,100,255});
    pixel(90,35,{100,100,100,255});
    pixel(90,36,{255,0,0,255});
    pixel(85,40,{0,255,0,255});
    pixel(230,115,{0,0,255,255});
    pixel(230,116,{100,100,100,255});
    pixel(240,36,{100,100,100,255});
    check(engine.render(pixels.data(),.1,error),error);
    pixel(90,36,{100,100,100,255});
    pixel(90,50,{255,0,0,255});
    pixel(230,129,{0,0,255,255});
    pixel(230,130,{100,100,100,255});
    check(engine.render(pixels.data(),.2,error),error);
    pixel(90,50,{100,100,100,255});
    check(engine.render(pixels.data(),.31,error),error);
    pixel(90,50,{100,100,100,255});
    const auto incompatibleOrder=changed(fixedImage,
        "<canvas id='c' width='320' height='180'></canvas>\n<canvas id='badge' width='4' height='4'></canvas>",
        "<canvas id='badge' width='4' height='4'></canvas>\n<canvas id='c' width='320' height='180'></canvas>");
    check(engine.load(bundle(manifest(fixedScript,incompatibleOrder)),error),error);
    sample(100,100,100);

    const std::string groupedCanvas = changed(placedCanvas, "<canvas id='c'",
        "<div id='matte'></div><div id='stack'><canvas id='c'") + "</div>";
    check(engine.load(bundle(manifest(placementScript, groupedCanvas)), error), error);
    check(engine.render(pixels.data(),0,error),error);
    pixel(7,9,{255,100,100,255});
    pixel(8,9,{255,34,34,255});
    pixel(11,10,{255,169,0,255});
    pixel(14,9,{255,100,100,255});

    const std::string croppedImage = setup + R"JS(
var asset=__ls_asset('webimage/tiles');
ctx.fillStyle='#646464';ctx.fillRect(0,0,320,180);
var nativeLayers=__ls_layers, group=false, malformed=false;
__ls_layers=()=>{
 const layers=nativeLayers();
 const image=['css-image',.5,'source-over',malformed?layers[0][0]:asset,[1,0,1,1,12,10,3,2]];
 layers.push(group?['group',1,'screen',[image]]:image);
 return layers;
};
setTimeout(()=>{group=true;},100);
setTimeout(()=>{malformed=true;},200);
)JS";
    check(engine.load(bundle(manifest(croppedImage)),error),error);
    check(engine.render(pixels.data(),0,error),error);
    pixel(11,10,{100,100,100,255});
    pixel(13,10,{50,50,178,255});
    pixel(15,10,{100,100,100,255});
    check(engine.render(pixels.data(),.1,error),error);
    pixel(12,10,{126,100,152,255});
    pixel(13,10,{100,100,178,255});
    pixels.fill(0xa5);
    check(!engine.render(pixels.data(),.2,error)&&error=="Invalid CSS background image",
          "CSS image row rejects a regular canvas handle");
    check(std::all_of(pixels.begin(),pixels.end(),[](auto byte){return byte==0xa5;}),
          "invalid CSS image row preserves caller pixels");

    const std::string dataUrl="data:image/svg+xml,%3Csvg%20width%3D%274%27%20height%3D%272%27%2F%3E";
    const std::string inlineImageFields="\"entry\":\"pages/main.html\",\"images\":["
        "{\"name\":\"images/inline.svg\",\"asset\":\"webimage/tiles\",\"width\":4,\"height\":2,"
        "\"dataUrl\":"+quote(dataUrl)+"}],";
    const std::string inlineImageHtml="<style>#matte{position:fixed;inset:0;background-image:url(\""+dataUrl+
        "\");background-repeat:no-repeat;background-position:center;background-size:100% 100%;}</style>"
        "<div id='matte'></div>"+canvas;
    const std::string inlineImageScript=setup+R"JS(
var image=document.getElementById('matte');
setTimeout(()=>{image.style.backgroundImage='url("' + imageSource + '#different")';},100);
)JS";
    const std::string inlineScript="var imageSource="+quote(dataUrl)+";"+inlineImageScript;
    check(engine.load(bundle(manifest(inlineScript,inlineImageHtml,inlineImageFields,45)),error),error);
    check(engine.render(pixels.data(),0,error),error);
    pixel(1,1,{255,0,0,255});
    pixel(318,1,{0,0,255,255});
    check(engine.render(pixels.data(),.1,error),error);
    check(pixels[0]==0&&pixels[1]==0&&pixels[2]==0,"modified SVG data URL has no backing");
    check(!engine.load(bundle(manifest(inlineScript,inlineImageHtml,inlineImageFields,40)),error)&&
          error.find("Invalid inline CSS SVG resource")!=std::string::npos,"version gate for inline CSS SVG");

    const std::string lateImageHtml="<style>#panel{position:absolute;left:12px;top:10px;width:3px;height:2px}</style>"
        +canvas+"<div id='panel' data-scope></div>";
    const std::string lateStyle=setup+R"JS(
ctx.fillStyle='#646464';ctx.fillRect(0,0,320,180);
const sheet=document.createElement('style');
sheet.textContent='#panel[data-scope]{background:url("'+imageSource+'") left top / 3px 2px no-repeat}';
setTimeout(()=>document.head.appendChild(sheet),100);
setTimeout(()=>sheet.remove(),200);
)JS";
    check(engine.load(bundle(manifest("var imageSource="+quote(dataUrl)+";"+lateStyle,lateImageHtml,inlineImageFields,45)),error),error);
    sample(100,100,100);
    check(engine.render(pixels.data(),.1,error),error);
    pixel(11,10,{100,100,100,255});
    pixel(12,10,{255,0,0,255});
    pixel(14,10,{0,0,255,255});
    pixel(15,10,{100,100,100,255});
    check(engine.render(pixels.data(),.2,error),error);
    solid(pixels,100,100,100);

    const std::string malformedPlacement = placementScript + R"JS(
var renderLayers = __ls_layers;
var malformed = [null, {0:8,1:9,2:6,3:2,4:0,length:5}, [8,9,6,2], [8,9,6,2,0,0],
                 [Infinity,9,6,2,0], [8,9,-6,2,0], [8,9,6,65537,0], [8,9,6,2,2], ['8',9,6,2,0]];
var revoked = Proxy.revocable([],{});
revoked.revoke();
malformed.push(revoked.proxy,Object.defineProperty([8,9,6,2,0],0,{get(){throw Error('bad offset');}}));
__ls_layers = function(){
 const layers = renderLayers();
 if(malformed.length)layers[1][3] = malformed.shift();
 return layers;
};
)JS";
    check(engine.load(bundle(manifest(malformedPlacement, placedCanvas)), error), error);
    for(int i=0;i<11;++i){
        pixels.fill(0xa5);
        error.clear();
        check(!engine.render(pixels.data(),0,error) &&
              (i<9 ? error == "Web layer composition failed" : error.find("canvas placement: ")==0),
              "malformed placed canvas row rejected");
        check(std::all_of(pixels.begin(),pixels.end(),[](auto byte){return byte == 0xa5;}),
              "malformed placed canvas row preserved caller pixels");
    }
    check(engine.render(pixels.data(),0,error),error);
    pixel(8,9,{255,34,34,255});

    const std::string dom = R"HTML(
<html class='project'><head><meta class='marker'></head><body class='before'>
  <main id='panel' class='panel idle idle'>
    <div class='stage'><canvas id='c' class='surface' width='320' height='180'></canvas></div>
    <span id='first' class='marker'></span><input id='second' class='marker'>
  </main>
  <span id='outside' class='marker'></span>
</body></html>
)HTML";
    check(engine.load(bundle(manifest(setup + R"JS(
var panel=document.getElementById('panel'), classes=panel.classList;
assert(c===document.querySelector('html.project .panel CANVAS.surface') && c.parentElement.matches('.stage'),'authored canvas nesting');
assert(panel===document.querySelector('#panel') && panel.parentElement===document.body,'plain authored wrapper');
assert(panel.querySelector('.panel')===null && panel.matches('main.panel'),'element query excludes its root');
var markers=panel.querySelectorAll('input.marker, span.marker, .marker');
assert(markers.map(element=>element.id).join(',')==='first,second','selector list keeps document order without duplicates');
assert(document.querySelectorAll('.marker').length===3 && document.querySelector('canvas::before')===null,'body matching and pseudo-element exclusion');
assert(classes===panel.classList && classes.length===2 && classes.item(1)==='idle','stable class tokens in source order');
assert(classes.toggle('idle',false)===false && classes.toggle('active')===true,'toggle state');
classes.add('active','detail','ready');
assert(classes.replace('active','ready') && String(classes)==='panel ready detail','replace keeps the earlier token position');
assert(!classes.replace('missing','prior'),'missing class is unchanged');
classes.remove('ready');
panel.className='panel ready';
assert([...classes].join(',')==='panel,ready' && document.querySelector('.panel.ready')===panel,'live class and selector state');
try{classes.add('atomic','two tokens');assert(false,'invalid class accepted');}
catch(error){assert(error.name==='InvalidCharacterError' && !classes.contains('atomic'),'class mutation validates before changing');}
try{classes.toggle('');assert(false,'empty class accepted');}
catch(error){assert(error.name==='SyntaxError','empty class error');}
document.body.classList.value='after';
assert(document.querySelector('body.after')===document.body,'body class reflection');
var detached=document.createElement('section'), added=document.createElement('span');
added.classList.add('marker');
detached.appendChild(added);
assert(detached.querySelector('*')===added && document.querySelectorAll('.marker').length===3,'detached descendants are locally queryable');
panel.appendChild(detached);
assert(panel.querySelectorAll('.marker').length===3 && markers.length===2,'attached descendants and static query result');
document.body.appendChild(added);
assert(detached.querySelector('.marker')===null && panel.querySelectorAll('.marker').length===2
 && document.querySelectorAll('.marker').length===4 && added.parentElement===document.body,'reparenting updates queries');
ctx.fillStyle='green';ctx.fillRect(0,0,320,180);
)JS", dom)), error), error);
    sample(0, 128, 0);
    check(engine.load(bundle(good), error), error); sample(0, 0, 255);

    // Every rejected candidate must leave the previously loaded blue wallpaper usable.
    std::vector<std::string> invalid = {
        changed(good, "\"version\":9", "\"version\":8"),
        changed(good, "\"version\":9", "\"version\":65535"),
        changed(good, "\"entry\":\"pages/main.html\"", "\"entry\":null"),
        changed(good, "\"entry\":\"pages/main.html\"", "\"entry\":42"),
        changed(good, "\"images\":[" + resource + "]", "\"images\":null"),
        changed(good, "\"images\":[" + resource + "]", "\"images\":{}"),
        changed(good, resource, changed(resource, "\"asset\":\"webimage/tiles\",", "")),
        changed(good, resource, changed(resource, "\"name\":\"images/tiles.png\",", "")),
        changed(good, resource, changed(resource, "webimage/tiles", "missing")),
        changed(good, resource, resource + "," + changed(resource, "images/tiles.png", "IMAGES/TILES.PNG"))
    };
    for (const std::string path : {"", "../main.html", "/main.html", "pages//main.html", "pages/./main.html", "pages/../main.html", "C:/main.html", "pages\\main.html"})
        invalid.push_back(changed(good, "\"entry\":\"pages/main.html\"", "\"entry\":" + quote(path)));
    for (const std::string field : {"width", "height"})
        for (const std::string value : {"0", "\"4\"", "1.5", "1e999", "16385", "null"}) {
            const std::string old = "\"" + field + "\":" + (field == "width" ? "4" : "2");
            invalid.push_back(changed(good, resource, changed(resource, old, "\"" + field + "\":" + value)));
        }
    std::string many;
    for (int i = 0; i < 1025; ++i) {
        if (i) many += ',';
        many += changed(resource, "images/tiles.png", "images/" + std::to_string(i) + ".png");
    }
    invalid.push_back(changed(good, "\"images\":[" + resource + "]", "\"images\":[" + many + "]"));
    for (size_t i = 0; i < invalid.size(); ++i) {
        check(!engine.load(bundle(invalid[i]), error), "invalid web metadata candidate " + std::to_string(i) + " must reject");
        sample(0, 0, 255);
    }
    check(!engine.load(bundle(manifest(setup + "throw Error('startup failure');")), error), "startup error rejects candidate");
    sample(0, 0, 255);

    // Promise jobs execute after the queued image load during the first render.
    check(engine.load(bundle(manifest(setup + R"JS(
var img=new Image();img.src='../images/tiles.png';
img.decode().then(function(){assert(img.naturalWidth===4 && img.naturalHeight===2,'decode natural size');ctx.drawImage(img,2,0,2,2,0,0,320,180);});
)JS")), error), error); sample(0, 0, 255);

    check(engine.load(bundle(manifest(setup + R"JS(
var img=new Image();img.src='../images/tiles.png';
img.onload=function(){
 assert(img.naturalWidth===4,'initial load');img.onload=null;img.src='../images/missing.png';
 assert(img.naturalWidth===0 && img.naturalHeight===0 && img.currentSrc==='' && !img.complete,'failed src resets immediately');
 img.onerror=function(){assert(img.complete && img.naturalWidth===0 && img.naturalHeight===0 && img.currentSrc==='','failed image state');ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);};
};
)JS")), error), error);
    sample(0, 0, 0); sample(0, 0, 255);

    // Version 1 projects resolve asset names directly and use backing dimensions.
    check(engine.load(bundle(manifest(setup + R"JS(
var img=new Image();img.onload=function(){assert(img.naturalWidth===2 && img.naturalHeight===1,'legacy backing dimensions');ctx.drawImage(img,1,0,1,1,0,0,320,180);};img.src='images/tiles.png';
)JS", canvas, "", 1, "images/tiles.png")), error), error); sample(0, 0, 255);

    // Unattached canvases must release native surfaces rather than accumulating
    // in a strong DOM registry until they exceed the aggregate allocation limit.
    check(engine.load(bundle(manifest(setup + R"JS(
for(var i=0;i<400;i++)document.createElement('canvas');
assert(document.querySelectorAll('canvas').length===1,'offscreen canvases absent from DOM');
ctx.fillStyle='green';ctx.fillRect(0,0,320,180);
)JS")), error), error); sample(0, 128, 0);

    // Animation callbacks share the render timestamp and can cancel a callback
    // that has yet to run. Requests made by a callback wait for the next frame.
    check(engine.load(bundle(manifest(setup + R"JS(
var order=[];
try{requestAnimationFrame(null);assert(false,'invalid callback accepted');}
catch(error){assert(error instanceof TypeError,'invalid callback must fail at registration');}
var canceledBeforeFrame=requestAnimationFrame(()=>assert(false,'pre-frame cancellation'));
cancelAnimationFrame(canceledBeforeFrame);
requestAnimationFrame(function(time){
 assert(time===125.5 && time===performance.now(),'first animation timestamp');
 order.push('first');
 cancelAnimationFrame(String(canceledDuringFrame));
 requestAnimationFrame(function(nextTime){
  assert(nextTime===250 && nextTime===performance.now(),'next animation timestamp');
  assert(order.join(',')==='first,last,timer','animation order across frames');
  ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);
 });
});
var canceledDuringFrame=requestAnimationFrame(()=>assert(false,'same-frame cancellation'));
requestAnimationFrame(function(time){
 assert(time===125.5 && time===performance.now(),'shared animation timestamp');
 order.push('last');
 ctx.fillStyle='green';ctx.fillRect(0,0,320,180);
});
setTimeout(()=>requestAnimationFrame(()=>order.push('timer')),100);
)JS")), error), error);
    check(engine.render(pixels.data(), .1255, error), error); solid(pixels, 0, 128, 0);
    check(engine.render(pixels.data(), .25, error), error); solid(pixels, 0, 0, 255);

    // A frame exception leaves the caller's prior pixels intact. The current
    // candidate still dispatches the remaining callbacks and can render again.
    check(engine.load(bundle(manifest(setup + R"JS(
ctx.fillStyle='green';ctx.fillRect(0,0,320,180);
var completedAfterFailure=false;
requestAnimationFrame(function(){throw Error('one-shot frame failure');});
requestAnimationFrame(function(){
 completedAfterFailure=true;
 requestAnimationFrame(()=>{ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);});
});
setTimeout(()=>assert(completedAfterFailure,'remaining animation callbacks were lost'),100);
)JS")), error), error);
    const Frame prior = pixels;
    check(!engine.render(pixels.data(), 0, error), "frame error is reported");
    check(error.find("one-shot frame failure") != std::string::npos, error);
    check(pixels == prior, "frame error preserves caller's prior frame");
    check(engine.render(pixels.data(), .1, error), error); solid(pixels, 0, 0, 255);
    check(!engine.load(bundle(manifest("throw Error('later startup failure');")), error), "later startup candidate rejects");
    sample(0, 0, 255);

    const std::string mount = "<app-root id='mount'></app-root><div id='overlay'></div>";
    check(!engine.load(bundle(manifest("document.createElement('canvas');", mount)), error),
        "a detached startup canvas does not qualify as a wallpaper");
    check(engine.load(bundle(manifest(R"JS(
var main=document.createElement('canvas'), overlay=document.createElement('canvas');
var app=document.getElementById('mount'), over=document.getElementById('overlay');
main.width=overlay.width=320;main.height=overlay.height=180;
var picture=main.getContext('2d'),top=overlay.getContext('2d');
picture.fillStyle='red';picture.fillRect(0,0,320,180);
top.fillStyle='blue';top.fillRect(0,0,320,180);
document.addEventListener('DOMContentLoaded',function(){
 setTimeout(()=>{over.appendChild(overlay);app.appendChild(main);},100);
 setTimeout(()=>{overlay.remove();},200);
 setTimeout(()=>{over.appendChild(main);app.appendChild(overlay);},300);
 setTimeout(()=>{
  const marker=document.createComment('insertion reference');
  over.insertBefore(marker,main);
  over.insertBefore(overlay,marker);
  if(over.childNodes.length!==3||over.children.length!==2||overlay.nextSibling!==marker)
   throw Error('DOM insertion did not preserve mixed node order');
 },400);
 setTimeout(()=>{over.insertBefore(main,overlay);},500);
});
)JS", mount)), error), error);
    check(engine.render(pixels.data(), 0, error), error); solid(pixels, 0, 0, 0);
    check(engine.render(pixels.data(), .1, error), error); solid(pixels, 0, 0, 255);
    check(engine.render(pixels.data(), .2, error), error); solid(pixels, 255, 0, 0);
    check(engine.render(pixels.data(), .3, error), error); solid(pixels, 255, 0, 0);
    check(engine.render(pixels.data(), .4, error), error); solid(pixels, 255, 0, 0);
    check(engine.render(pixels.data(), .5, error), error); solid(pixels, 0, 0, 255);

    check(engine.load(bundle(manifest(setup + R"JS(
ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);
window.wallpaperPropertyListener={setPaused(paused){
 if(paused)Promise.resolve().then(()=>{ctx.fillStyle='red';ctx.fillRect(0,0,320,180);});
}};
)JS")), error), error);
    check(engine.render(pixels.data(), 0, error), error); solid(pixels, 0, 0, 255);
    check(engine.setWebPlayback(true, 30, error), error);
    check(!engine.setWebPlayback(false, 0, error), "invalid playback rate leaves the wallpaper paused");
    check(engine.render(pixels.data(), 0, error), error); solid(pixels, 0, 0, 255);
    check(engine.setWebPlayback(false, 30, error), error);
    check(engine.render(pixels.data(), 0, error), error); solid(pixels, 255, 0, 0);

    const auto lateListener = manifest(setup + R"JS(
ctx.fillStyle='red';ctx.fillRect(0,0,320,180);
document.addEventListener('DOMContentLoaded',()=>Promise.resolve().then(()=>{
 let userCalls=0,generalCalls=0;
 window.wallpaperPropertyListener={
  applyUserProperties(){if(++userCalls!==1)throw Error('duplicate initial user settings');},
  applyGeneralProperties({fps}){
   if(userCalls!==1||++generalCalls!==1||fps!==30)throw Error('incorrect initial general settings');
   ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);
  }
 };
}));
)JS");
    check(engine.load(bundle(lateListener), error), error);
    check(engine.render(pixels.data(), 0, error), error); solid(pixels, 255, 0, 0);
    check(engine.render(pixels.data(), .017, error), error); solid(pixels, 0, 0, 255);
    check(engine.render(pixels.data(), .034, error), error); solid(pixels, 0, 0, 255);

    const auto queuedStartup = manifest(R"JS(
let ctx,settings=[],remainingTimer=false,delayedTimer=false;
function fill(color){ctx.fillStyle=color;ctx.fillRect(0,0,320,180);}
document.addEventListener('DOMContentLoaded',()=>{
 setTimeout(()=>Promise.resolve().then(()=>setTimeout(()=>{
  const canvas=document.createElement('canvas');
  canvas.width=320;canvas.height=180;
  ctx=canvas.getContext('2d');
  document.body.appendChild(canvas);
  window.wallpaperPropertyListener={
   applyUserProperties(){settings.push('user');},
   applyGeneralProperties({fps}){
    settings.push(fps);
    fill('blue');
   }
  };
  setTimeout(()=>{remainingTimer=true;fill('red');},0);
 },0)),0);
 setTimeout(()=>{delayedTimer=true;fill('green');},100);
 requestAnimationFrame(time=>{
  if(time!==0||settings.join()!=='user,30'||!remainingTimer||delayedTimer)
   throw Error('startup settings or task ordering');
  fill('white');
 });
});
)JS", "<div></div>");
    check(engine.load(bundle(queuedStartup), error), error);
    check(engine.setWebPlayback(true, 30, error), error);
    sample(0, 0, 255);
    check(engine.setWebPlayback(false, 30, error), error);
    sample(255, 255, 255);
    check(engine.render(pixels.data(), .099, error), error); solid(pixels, 255, 255, 255);
    check(engine.render(pixels.data(), .1, error), error); solid(pixels, 0, 128, 0);

    const auto scriptCheckpoint=manifest(setup+R"JS(
assert(firstScriptJob&& !firstScriptTimer,'microtasks run between scripts without advancing timers');
Promise.resolve().then(()=>{
 window.wallpaperPropertyListener={applyUserProperties(){window.propertyDelivered=true;}};
});
document.addEventListener('DOMContentLoaded',()=>{
 assert(propertyDelivered&&!firstScriptTimer,'script jobs precede property delivery and DOM ready');
 ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);
});
)JS");
    const auto firstScript=R"JS(
var firstScriptJob=false,firstScriptTimer=false;
Promise.resolve().then(()=>Promise.resolve().then(()=>{firstScriptJob=true;}));
setTimeout(()=>{firstScriptTimer=true;},0);
)JS";
    check(engine.load(bundle(changed(scriptCheckpoint,"\"scripts\":[",
          "\"scripts\":[{\"name\":\"first.js\",\"source\":"+quote(firstScript)+"},")),error),error);
    sample(0,0,255);
    const auto recursiveJob=manifest("function repeat(){Promise.resolve().then(repeat);} repeat();");
    check(!engine.load(bundle(recursiveJob),error)&&error=="Web script startup microtask limit",
          "recursive startup microtasks stop at the startup count limit");
    sample(0,0,255);

    const std::string resources=R"JSON("entry":"pages/main.html","resources":[
      {"name":"data/settings.json","type":"application/json","text":"{\"enabled\":true}"},
      {"name":"data/Motd.txt","type":"text/plain","text":"Café"}],)JSON";
    const auto requestWall=manifest(setup+R"JS(
var jsonReady=false,textReady=false,blocked=false;
function paint(){if(jsonReady&&textReady&&blocked){ctx.fillStyle='blue';ctx.fillRect(0,0,320,180);}}
var xhr=new XMLHttpRequest();
xhr.open('GET','../data/settings.json?cache=0');xhr.responseType='json';
xhr.addEventListener('load',function(){
 assert(xhr.status===200&&xhr.readyState===4&&xhr.response.enabled===true,'local XHR JSON');
 jsonReady=true;paint();
});
xhr.send();
fetch('../data/Motd.txt').then(r=>{assert(r.ok&&r.status===200,'local fetch status');return r.text();})
 .then(text=>{assert(text==='Café','local fetch UTF-8');textReady=true;paint();});
fetch('../../private.txt').then(()=>{throw Error('opened path outside wallpaper');},()=>{blocked=true;paint();});
)JS",canvas,resources,40);
    check(engine.load(bundle(requestWall),error),error);
    check(engine.render(pixels.data(),0,error),error);solid(pixels,0,0,255);
    auto oldRequestWall=requestWall;
    oldRequestWall.replace(oldRequestWall.find("\"version\":40"),12,"\"version\":39");
    check(!engine.load(bundle(oldRequestWall),error),"resource catalog requires its schema");
    check(error.find("version 40")!=std::string::npos,error);
    check(!engine.load(bundle(manifest(setup,canvas,R"("resources":[{"name":"../escape.txt","type":"text/plain","text":"bad"}],)",40)),error),
        "invalid paths reject a web resource catalog");
    check(engine.render(pixels.data(),.01,error),error);solid(pixels,0,0,255);
    const auto basedRequest=manifest(R"JS(
var base=document.querySelector('base'),anchor=document.createElement('a');
anchor.href='settings.json';
if(!base||base.getAttribute('href')!=='../data/'||document.baseURI!=='file:///wallpaper/data/'||
 anchor.pathname!=='/wallpaper/data/settings.json')throw Error('incorrect local HTML base');
fetch('settings.json').then(response=>response.json()).then(data=>{
 if(!data.enabled)throw Error('wrong local base response');
 const canvas=document.createElement('canvas');
 canvas.width=320;canvas.height=180;
 document.getElementById('surface').appendChild(canvas);
 const context=canvas.getContext('2d');
 context.fillStyle='blue';context.fillRect(0,0,320,180);
});
)JS","<html><head><base href='../data/'></head><body><div id='surface'></div></body></html>",resources,40);
    check(engine.load(bundle(basedRequest),error),error);
    check(engine.render(pixels.data(),0,error),error);solid(pixels,0,0,255);

    const std::string modules=R"JSON("entry":"pages/main.html","modules":{
      "entries":["pages/boot.mjs","lib/color café.mjs","pages/inline.mjs"],
      "sources":[
       {"name":"pages/boot.mjs","source":"import { color } from '../lib/color%20caf%C3%A9.mjs'; await Promise.resolve(); if(import.meta.url!=='file:///wallpaper/pages/boot.mjs'||document.readyState!=='interactive')throw Error('module document state'); window.order.push('boot'); document.addEventListener('DOMContentLoaded',()=>{ if(order.join()!=='classic,shared,boot,inline')throw Error('module order or duplicate evaluation'); ctx.fillStyle=color; ctx.fillRect(0,0,320,180); });"},
       {"name":"lib/color café.mjs","source":"if(import.meta.url!=='file:///wallpaper/lib/color%20caf%C3%A9.mjs')throw Error('module URL'); const asset=new URL('../assets/texture café.png',import.meta.url); asset.searchParams.set('variant','blue + teal'); if(asset.href!=='file:///wallpaper/assets/texture%20caf%C3%A9.png?variant=blue+%2B+teal')throw Error('module-relative asset URL'); window.order.push('shared'); export const color='red';"},
       {"name":"pages/inline.mjs","source":"window.order.push('inline'); setTimeout(()=>import('./later.mjs').then(({color})=>{ctx.fillStyle=color;ctx.fillRect(0,0,320,180);}),50);"},
       {"name":"pages/later.mjs","source":"export const color='blue';"}
      ]},)JSON";
    const auto modular=manifest(setup+"window.order=['classic'];",canvas,modules,41);
    check(engine.load(bundle(modular),error),error);
    check(engine.render(pixels.data(),0,error),error);solid(pixels,255,0,0);
    check(engine.render(pixels.data(),.05,error),error);solid(pixels,0,0,255);
    auto oldModule=modular;
    oldModule.replace(oldModule.find("\"version\":41"),12,"\"version\":40");
    check(!engine.load(bundle(oldModule),error),"module catalog requires its schema");
    check(error.find("version 41")!=std::string::npos,error);
    auto escapingModule=modular;
    const std::string import="../lib/color%20caf%C3%A9.mjs";
    escapingModule.replace(escapingModule.find(import),import.size(),"../%2e%2e/private.mjs");
    check(!engine.load(bundle(escapingModule),error),"Web module path outside the project is rejected");
    check(error.find("escapes root")!=std::string::npos,error);
    check(engine.render(pixels.data(),.06,error),error);solid(pixels,0,0,255);

    const auto lazyCanvas=manifest(R"JS(
const target=document.getElementById('anchor');
let paint;
const observer=new IntersectionObserver(([entry])=>{
 if(entry.target!==target||entry.boundingClientRect.width!==50||entry.rootBounds.width!==320)
  throw Error('intersection geometry');
 const rect=target.getBoundingClientRect();
 if(!(rect instanceof DOMRect)||!(entry.boundingClientRect instanceof DOMRectReadOnly)||
    rect.x!==entry.boundingClientRect.x||rect.x!==(entry.isIntersecting?33:330)||
    target.clientWidth!==50||target.offsetParent!==null)
  throw Error('inconsistent CSS box geometry');
 if(!paint){
  if(!entry.isIntersecting||entry.intersectionRatio!==1||entry.time!==0)
   throw Error('initial intersection');
  const canvas=document.body.appendChild(document.createElement('canvas'));
  canvas.width=320;canvas.height=180;
  paint=canvas.getContext('2d');
 }
 paint.fillStyle=entry.isIntersecting?'red':'blue';
 paint.fillRect(0,0,320,180);
});
observer.observe(target);
setTimeout(()=>{target.style.transform='translateX(310px)';},20);
)JS","<div id='anchor' style='position:fixed;left:20px;top:10px;width:50px;height:40px;transform:translateX(13px)'></div>",
      "\"entry\":\"index.html\",\"images\":[],");
    check(engine.load(bundle(lazyCanvas),error),error);
    check(engine.render(pixels.data(),0,error),error);solid(pixels,255,0,0);
    check(engine.render(pixels.data(),.02,error),error);solid(pixels,255,0,0);
    check(engine.render(pixels.data(),.04,error),error);solid(pixels,0,0,255);
    std::puts("Web image metadata, scheduling, natural cropping, CSS Canvas placement and candidate recovery checks passed.");
}
