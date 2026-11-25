/* Portable software Canvas2D checks. GPL-3.0. */
#include "../src/liveshell_canvas.hpp"
#include "../src/liveshell_css_shadow_mask.hpp"
#include "../src/liveshell_css_glow.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace liveshell_canvas;
static void check(bool ok,const char* message) { if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);} }
static Color at(const Canvas& c,int x,int y) { const size_t i=(y*c.width+x)*4;return {c.pixels[i],c.pixels[i+1],c.pixels[i+2],c.pixels[i+3]}; }
static bool near(int a,int b) { return std::abs(a-b)<=1; }
int main() {
	{
		using namespace liveshell_css_shadow;
		check(byte(255*dotCoverage({3,3,1,1,1,1},3,3))==202,"integer circle coverage follows the local edge ramp");
		check(byte(255*dotCoverage({3.55,3.9,.7,.7,.7,1},3,3))==203,"fractional circle coverage follows the local edge ramp");
		Canvas mask(8,8);
		const Disk outer{4,4,4},inner{4,4,1.5};
		const Dot edge{2,2,1,1,1,.5},excluded{4,4,.5,.5,.5,1};
		rasterize(mask,outer,inner,{edge,edge,excluded});
		check(at(mask,4,4).a==0,"source hole excludes the interior shadow");
		check(at(mask,2,2).a==162,"overlapping shadows composite before opacity");
		check(std::abs(sample(mask,3.,2.5)*255-at(mask,2,2).a*.5)<1e-12,"mask samples bilinearly between texels");
	}
	{
		using namespace liveshell_css_shadow;
		std::vector<float> kernel(15*15),work(kernel.size());
		kernel[7*15+7]=1;
		blurMask(kernel,work,15,15,2);
		check(byte(kernel[7*15+7]*255)==8&&kernel[7*15+2]==kernel[7*15+12]&&
			kernel[7*15+1]==0,"even blur windows yield a centered finite kernel");
		Canvas glow(40,40);
		const Dot source{20,20,5,5,5,1},caster{20,20,8,8,8,1};
		rasterizeGlow(glow,source,{{caster,4,{255,0,0,200}},{caster,4,{0,0,255,200}}});
		const auto mixed=at(glow,26,20);
		check(at(glow,20,20).a==0&&mixed.a>200&&mixed.r>mixed.b,"glows clip the source and paint first shadow on top");
	}
	{
		Canvas large(2048,2048);
		check(large.resize(0,0)&&large.pixels.capacity()==0,"shrinking returns pixel storage to the native budget");
		check(large.resize(8,8)&&large.pixels.size()==256,"a released canvas can be reused");
	}
	const Paint red(Color{255,0,0}),blue(Color{0,0,255}),white(Color{255,255,255});
	{
		Canvas source(1,1),target(2,1);
		target.pixels[4]=19;
		for(double opacity:{0.,.001,.25,1.,2.}){
			target.state.globalAlpha=opacity;
			for(int sa=0;sa<=255;++sa)for(int da=0;da<=255;++da){
				source.pixels={27,91,233,uint8_t(sa)};
				target.pixels[0]=206;target.pixels[1]=18;target.pixels[2]=125;target.pixels[3]=uint8_t(da);
				const double front=sa/255.*std::clamp(opacity,0.,1.),back=da/255.,falloff=1-front;
				const double alpha=std::min(1.,front+back*falloff);
				std::array<uint8_t,4> expected{0,0,0,byte(alpha*255)};
				if(alpha>0)for(size_t i=0;i<3;++i)
					expected[i]=byte((source.pixels[i]*front+target.pixels[i]*back*falloff)/alpha);
				target.drawImage(source,0,0,1,1,0,0,1,1);
				check(std::equal(expected.begin(),expected.end(),target.pixels.begin()),"source-over RGBA matches straight-alpha arithmetic");
				check(target.pixels[4]==19,"source-over leaves pixels outside the draw alone");
			}
		}
	}
	Canvas c(8,8);
	check(c.width==8&&c.pixels.size()==256&&at(c,0,0).a==0,"transparent initial surface");
	c.fillRect(-2,-2,4,4,red);
	check(at(c,0,0).r==255&&at(c,1,1).a==255&&at(c,2,2).a==0,"rectangle clipping");
	c.clearRect(0,0,8,8);c.translate(3,2);c.scale(2,2);c.fillRect(0,0,1,1,red);
	check(at(c,3,2).r==255&&at(c,4,3).r==255&&at(c,2,2).a==0,"composed translation and scale");
	{
		Canvas transformed(12,10);
		transformed.setTransform(2,0,0,1,3,2);
		const auto before=transformed.state.transform;
		transformed.save();
		transformed.transform(0,1,-1,0,3,4);
		const std::array<double,6> composed={0,1,-2,0,9,6};
		check(transformed.state.transform==composed,"Canvas transform postmultiplies the current matrix");
		transformed.fillRect(0,0,1,1,red);
		check(at(transformed,7,6).r==255&&at(transformed,8,6).r==255&&at(transformed,9,6).a==0,
		      "Canvas uses the composed transform when drawing");
		transformed.transform(1,0,0,1e13,0,0);
		check(transformed.state.transform==composed,"Canvas preserves its matrix when a transform exceeds the coordinate limit");
		transformed.restore();
		check(transformed.state.transform==before,"restoring Canvas state restores its transform");
	}
	c.setTransform(1,0,0,1,0,0);c.clearRect(0,0,8,8);
	c.translate(4,4);c.rotate(3.141592653589793/2);c.fillRect(0,0,2,1,blue);
	check(at(c,3,4).b==255&&at(c,3,5).b==255&&at(c,4,4).a==0,"rotated rectangle inverse mapping");
	c.setTransform(1,0,0,1,0,0);c.clearRect(0,0,8,8);c.fillRect(4,4,-2,-2,red);
	check(at(c,2,2).r==255&&at(c,4,4).a==0,"negative rectangle size grows backward");
	c.fillRect(0,0,8,8,blue);c.state.globalAlpha=.5;c.fillRect(0,0,1,1,red);
	check(near(at(c,0,0).r,128)&&near(at(c,0,0).b,128)&&at(c,0,0).a==255,"source-over premultiplied compositing");
	c.state.blend=Blend::Copy;c.fillRect(0,0,1,1,red);
	check(near(at(c,0,0).a,128)&&at(c,0,0).r==255&&at(c,1,1).a==0,"copy clears outside source geometry");
	c.state.globalAlpha=1;c.state.blend=Blend::SourceOver;c.fillRect(0,0,8,8,white);
	c.state.blend=Blend::DestinationIn;c.fillRect(0,0,2,2,Paint(Color{255,0,0,128}));
	check(near(at(c,0,0).a,128)&&at(c,0,0).g==255&&at(c,3,3).a==0,"destination-in alpha mask");
	c.state.blend=Blend::DestinationOut;c.fillRect(0,0,1,1,Paint(Color{0,0,0,128}));
	check(near(at(c,0,0).a,64)&&near(at(c,1,1).a,128),"destination-out erases coverage");
	c.state.blend=Blend::SourceOver;c.clearRect(0,0,8,8);c.fillRect(0,0,1,1,Paint(Color{100,20,10,128}));
	c.state.blend=Blend::Lighter;c.fillRect(0,0,1,1,Paint(Color{20,100,10,128}));
	check(at(c,0,0).a==255&&near(at(c,0,0).r,60)&&near(at(c,0,0).g,60),"lighter adds premultiplied channels");
	c.state.globalAlpha=0;c.clearRect(0,0,1,1);check(at(c,0,0).a==0,"clear ignores alpha and blend");
	Canvas glyph(16,8);
	glyph.fillRect(0,0,16,8,Paint(Color{0,0,0}));glyph.fillText("A",0,8,white,8);
	const auto mask=glyph.pixels;
	glyph.state.blend=Blend::Multiply;glyph.fillRect(0,0,16,8,Paint(Color{40,160,220}));
	for(size_t i=0;i<mask.size();i+=4) {
		check(glyph.pixels[i]==(mask[i]?40:0)&&glyph.pixels[i+1]==(mask[i]?160:0)&&glyph.pixels[i+2]==(mask[i]?220:0)&&glyph.pixels[i+3]==255,"multiply tints white glyph and preserves black background");
	}
	glyph.resize(16,8);glyph.fillRect(0,0,16,8,white);glyph.fillText("A",0,8,Paint(Color{0,0,0}),8);
	const auto lightMask=glyph.pixels;
	glyph.state.blend=Blend::Screen;glyph.fillRect(0,0,16,8,Paint(Color{40,160,220}));
	for(size_t i=0;i<lightMask.size();i+=4) {
		check(glyph.pixels[i]==(lightMask[i]?255:40)&&glyph.pixels[i+1]==(lightMask[i]?255:160)&&glyph.pixels[i+2]==(lightMask[i]?255:220),"screen tints black glyph and preserves white background");
	}
	Canvas alpha(2,1);
	for(Blend blend:{Blend::Multiply,Blend::Screen}) {
		alpha.resize(2,1);alpha.fillRect(0,0,1,1,Paint(Color{0,0,255,128}));
		alpha.state.blend=blend;alpha.fillRect(0,0,2,1,Paint(Color{255,0,0,128}));
		const int expected=blend==Blend::Multiply?85:170;
		check(near(at(alpha,0,0).r,expected)&&near(at(alpha,0,0).b,expected)&&near(at(alpha,0,0).a,192),"partially transparent blend uses overlap and non-overlap contributions");
		check(at(alpha,1,0).r==255&&at(alpha,1,0).b==0&&at(alpha,1,0).a==128,"transparent backdrop preserves source colour");
		const auto stored=alpha.pixels;
		alpha.fillRect(0,0,2,1,Paint(Color{250,170,60,0}));check(alpha.pixels==stored,"transparent source leaves backdrop unchanged");
		alpha.state.globalAlpha=0;alpha.fillRect(0,0,2,1,white);check(alpha.pixels==stored,"zero global alpha preserves blended backdrop");
		alpha.resize(2,1);alpha.state.blend=blend;alpha.fillRect(0,0,1,1,Paint(Color{100,150,200,0}));
		check(at(alpha,0,0).a==0&&at(alpha,0,0).r==0,"fully transparent blended result has canonical zero RGB");
	}
	alpha.resize(2,1);alpha.fillRect(0,0,2,1,Paint(Color{255,255,255,64}));
	Canvas gain(1,1);gain.fillRect(0,0,1,1,white);gain.state.blend=Blend::Multiply;gain.state.globalAlpha=.5;gain.fillRect(0,0,1,1,red);
	check(at(gain,0,0).r==255&&near(at(gain,0,0).g,128)&&at(gain,0,0).a==255,"multiply honours partial global alpha");
	gain.resize(1,1);gain.fillRect(0,0,1,1,Paint(Color{0,0,0}));gain.state.blend=Blend::Screen;gain.state.globalAlpha=.5;gain.fillRect(0,0,1,1,white);
	check(near(at(gain,0,0).r,128)&&near(at(gain,0,0).g,128)&&at(gain,0,0).a==255,"screen honours partial global alpha");
	alpha.state.blend=Blend::SourceIn;alpha.fillRect(0,0,1,1,Paint(Color{255,0,0,128}));
	check(at(alpha,0,0).r==255&&near(at(alpha,0,0).a,32)&&at(alpha,1,0).a==0,"source-in masks source by destination and clears outside geometry");
	alpha.state.globalAlpha=.5;alpha.fillRect(0,0,1,1,white);
	check(at(alpha,0,0).r==255&&near(at(alpha,0,0).a,16),"source-in applies global alpha");
	Canvas atop(3,1);
	atop.fillRect(0,0,1,1,Paint(Color{0,0,255,128}));
	atop.fillRect(2,0,1,1,Paint(Color{0,255,0,64}));
	atop.state.blend=Blend::SourceAtop;
	atop.state.globalAlpha=.5;
	atop.fillRect(0,0,2,1,Paint(Color{255,0,0,128}));
	check(at(atop,0,0).r==64&&at(atop,0,0).b==191&&at(atop,0,0).a==128,
		"source-atop mixes straight colours by effective source alpha while preserving destination alpha");
	check(at(atop,1,0).a==0&&at(atop,1,0).r==0&&at(atop,2,0).g==255&&at(atop,2,0).a==64,
		"source-atop leaves a transparent backdrop and pixels outside the source intact");
	Canvas tint(1,1);tint.fillRect(0,0,1,1,white);
	atop.state.globalAlpha=0;
	const auto previous=atop.pixels;
	atop.drawImage(tint,0,0,1,1,0,0,1,1);
	check(atop.pixels==previous,"source-atop with zero global alpha leaves the backdrop intact");
	atop.state.globalAlpha=1;
	atop.drawImage(tint,0,0,1,1,0,0,1,1);
	check(at(atop,0,0).r==255&&at(atop,0,0).g==255&&at(atop,0,0).b==255&&at(atop,0,0).a==128,
		"opaque source-atop replaces colour while preserving the destination mask");
	check(c.resize(8,8),"resize resets state");
	for(int i=0;i<64;++i)check(c.save(),"bounded save succeeds");
	check(!c.save(),"save stack bound");c.translate(2,3);check(c.restore()&&c.state.transform[4]==0,"restore includes transforms");
	for(int i=1;i<64;++i)check(c.restore(),"restore remaining states");
	check(!c.restore(),"empty restore safe");
	Paint linear=Paint::linear(0,0,8,0);check(linear.addColorStop(0,{255,0,0})&&linear.addColorStop(1,{0,0,255}),"gradient stops");
	c.fillRect(0,0,8,8,linear);check(at(c,0,0).r>at(c,7,0).r&&at(c,0,0).b<at(c,7,0).b,"linear gradient direction");
	Paint glow=Paint::radial(4,4,0,4,4,4);glow.addColorStop(0,{255,255,255});glow.addColorStop(1,{255,255,255,0});
	c.clearRect(0,0,8,8);c.fillRect(0,0,8,8,glow);
	check(at(c,4,4).a>180&&at(c,0,0).a==0,"radial glow transparency");
	Paint premul=Paint::linear(0,0,1,0);premul.addColorStop(0,{255,0,0,0});premul.addColorStop(1,{0,0,255,255});
	check(premul.sample(.5,0).r==0&&premul.sample(.5,0).b==255,"gradient premultiplied stop interpolation");
	check(!glow.addColorStop(-1,{})&&!glow.addColorStop(std::numeric_limits<double>::quiet_NaN(),{}),"invalid stops rejected");
	Canvas image(4,1);image.fillRect(0,0,1,1,red);image.fillRect(1,0,1,1,blue);image.fillRect(2,0,1,1,white);
	image.drawImage(image,0,0,3,1,1,0,3,1);
	check(at(image,1,0).r==255&&at(image,2,0).b==255&&at(image,3,0).g==255,"overlapping self-image snapshots before writes");
	c.resize(8,8);c.translate(1,1);c.drawImage(image,0,0,2,1,0,0,4,2);
	check(at(c,1,1).r==255&&at(c,4,2).r==255&&at(c,0,0).a==0,"transformed scaled image");
	Canvas edge(2,1);edge.pixels={255,0,0,255,0,0,255,0};Canvas filtered(4,1);filtered.state.blend=Blend::Copy;
	filtered.drawImage(edge,0,0,2,1,0,0,4,1,true);
	check(at(filtered,0,0).r==255&&at(filtered,1,0).r==255&&at(filtered,1,0).b==0&&at(filtered,1,0).a==191,"bilinear image filtering interpolates premultiplied color");
	check(at(filtered,2,0).r==255&&at(filtered,2,0).a==64&&at(filtered,3,0).a==0,"bilinear edge clamp and alpha");
	{
		const std::array<uint8_t,8> identical{83,129,201,119,83,129,201,119};
		const std::array<uint8_t,8> transparent{83,129,201,0,83,129,201,0};
		for (const bool wrap : {false,true}) {
			const auto color=sampleImagePixel(identical.data(),2,1,.125,.875,true,wrap);
			check(color.r==83&&color.g==129&&color.b==201&&color.a==119,
				"uniform bilinear taps preserve straight RGBA");
			const auto clear=sampleImagePixel(transparent.data(),2,1,.125,.875,true,wrap);
			check(clear.r==0&&clear.g==0&&clear.b==0&&clear.a==0,
				"uniform transparent bilinear taps discard hidden RGB");
		}
	}
	filtered.fillRect(0,0,4,1,white);filtered.drawImage(edge,-1,0,2,1,0,0,4,1);
	check(at(filtered,0,0).a==0&&at(filtered,1,0).a==0&&at(filtered,2,0).r==255&&at(filtered,2,0).g==0,"source clipping retains proportional copy placement and transparent exterior");
	c.resize(32,16);c.fillText("Ab09",0,8,white,8);
	check(c.measureText("Ab09",8)==32,"monospace text width");
	int text_pixels=0;for(size_t i=3;i<c.pixels.size();i+=4)text_pixels+=c.pixels[i]!=0;
	check(text_pixels>40&&at(c,31,15).a==0,"ASCII bitmap text coverage and baseline");
	// Compare reported ink bounds with actual opaque glyph-cell coverage at
	// integral scales. Include leading/trailing spaces and descender glyphs.
	for(const auto& text:{std::string("M"),std::string(" j "),std::string("Ab09")})for(int size:{8,16}){
		Canvas glyph(128,64);glyph.fillText(text,8,32,white,size);const auto m=glyph.textMetrics(text,size);
		int left=128,right=0,top=64,bottom=0;
		for(int y=0;y<64;++y)for(int x=0;x<128;++x)if(at(glyph,x,y).a){left=std::min(left,x);right=std::max(right,x+1);top=std::min(top,y);bottom=std::max(bottom,y+1);}
		check(m.width==text.size()*size&&m.left==8-left&&m.right==right-8&&m.ascent==32-top&&m.descent==bottom-32,"text ink metrics bound actual bitmap pixels");
	}
	for(const auto& text:{std::string(),std::string("  "),std::string("\xc3\xa9")}){
		const auto m=c.textMetrics(text,8);check(m.width==text.size()*8&&m.left==0&&m.right==0&&m.ascent==0&&m.descent==0,"empty/nonrendered text keeps advance without fabricated ink");
	}
	const auto before=c.pixels;
	{
		Paint gradient=Paint::conic(0,0,0);
		const auto empty=gradient.sample(3,1);
		check(empty.a==0,"conic gradient with no stops is transparent");
		gradient.addColorStop(0,{255,0,0,255});
		gradient.addColorStop(1,{0,0,255,128});
		const auto halfway=gradient.sample(-1,0);
		check(halfway.r==128&&halfway.g==0&&halfway.b==128&&halfway.a==192,"conic keeps straight interpolation across alpha");
		gradient.coordinates[2]=std::acos(-1.)/2;
		const auto center=gradient.sample(0,0),east=gradient.sample(1,0);
		check(center.r==255&&center.a==255&&east.r==64&&east.b==191&&east.a==160,"conic rotates clockwise and uses its first color at the center");
	}
	const double nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
	c.fillRect(nan,0,2,2,red);c.fillRect(0,0,inf,2,red);c.fillRect(0,0,0,4,red);
	c.drawImage(image,0,0,inf,1,0,0,4,4);c.fillText("hello",0,0,white,inf);
	c.state.transform={nan,0,0,1,0,0};c.fillRect(0,0,4,4,red);
	check(c.pixels==before,"nonfinite and degenerate geometry ignored");
	c.state.transform={1e12,1e12,-1e12,1e12,1e12,-1e12};c.fillRect(-1e12,-1e12,1e12,1e12,red);
	check(!c.resize(2049,1)&&!c.resize(-1,2)&&c.width==32,"invalid resize preserves surface");
	Canvas max(2048,2048);check(max.pixels.size()==16*1024*1024,"16 MiB allocation bound");
	check(max.resize(0,0)&&max.pixels.empty(),"empty canvas permitted");max.fillRect(0,0,100,100,red);
	std::puts("All portable Canvas2D checks passed.");
}
