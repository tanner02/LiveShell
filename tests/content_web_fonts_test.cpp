// Actual Engine only. Gold pixels are literal authored rectangles, not Run/Canvas.
#include "liveshell_content.hpp"
#ifndef LIVESHELL_RUNTIME_BUDGET_MS
#define LIVESHELL_RUNTIME_BUDGET_MS 24
#endif
#include <vector>
#include <string>
#include <cstdio>
#include <stdexcept>
static unsigned long long checks=0;static unsigned renders=0;
static void need(bool okay,const std::string& why){++checks;if(!okay)throw std::runtime_error(why);}
static std::vector<uint8_t> blank(){std::vector<uint8_t> v(320*180*4,0);for(size_t i=3;i<v.size();i+=4)v[i]=255;return v;}
static void rectangle(std::vector<uint8_t>& v,int x,int y,int w,int h,bool red=false){for(int yy=y;yy<y+h;++yy)for(int xx=x;xx<x+w;++xx){const size_t at=size_t(yy*320+xx)*4;v[at]=255;v[at+1]=red?0:255;v[at+2]=red?0:255;v[at+3]=255;}}
static std::vector<uint8_t> gold(unsigned frame){auto v=blank();switch(frame%8){
 case 0:rectangle(v,5,6,2,3);break;
 case 1:rectangle(v,11,17,3,2);rectangle(v,21,15,1,4);break;
 case 2:rectangle(v,21,27,3,2);rectangle(v,31,25,1,4);break;
 case 3:rectangle(v,30,36,2,3);break;
 case 4:case 6:rectangle(v,0,0,64,48,true);break;
 case 5:break;
 case 7:rectangle(v,40,6,2,3);break;
 }return v;}
static void compare(const std::vector<uint8_t>& actual,const std::vector<uint8_t>& expected,const std::string& label){need(actual.size()==expected.size(),"RGBA size");for(size_t i=0;i<actual.size();++i){++checks;if(actual[i]!=expected[i])throw std::runtime_error(label+" byte="+std::to_string(i)+" xy="+std::to_string((i/4)%320)+","+std::to_string(i/4/320)+" channel="+std::to_string(i%4)+" actual="+std::to_string(actual[i])+" expected="+std::to_string(expected[i]));}}
static void render(liveshell_content::Engine& engine,unsigned frame){std::vector<uint8_t> pixels(320*180*4,0x55);std::string error;need(engine.render(pixels.data(),frame/30.,error),error);compare(pixels,gold(frame),"authored frame"+std::to_string(frame));++renders;}
int main(int argc,char** argv)try{
 need(argc==2,"fixture directory argument");const std::string directory=argv[1];liveshell_content::Engine engine;std::string error;need(engine.load(directory+"/valid.lsw",error),error);need(engine.type()=="web"&&engine.title()=="Authored provided font integration","valid identity");unsigned frame=0;for(;frame<16;++frame)render(engine,frame);
 for(const std::string name:{"bad-role","bad-gutter","bad-map","version12","future-version"}){need(!engine.load(directory+"/"+name+".lsw",error),"reject "+name);need(!error.empty()&&error.find("AUTHORED_CANDIDATE_RAN")==std::string::npos,"metadata rejects before candidate script "+name);need(engine.title()=="Authored provided font integration","failed reload preserves old owner");render(engine,frame++);}
 std::vector<uint8_t> unicodePixels(320*180*4);
 need(engine.load(directory+"/unicode.lsw",error),error);
 need(engine.render(unicodePixels.data(),0,error),error);
 compare(unicodePixels,gold(1),"Unicode BMP and supplementary-plane pixels");
 ++renders;
 for(const std::string name:{"unicode-legacy","unicode-surrogate","unicode-duplicate"}){
  need(!engine.load(directory+"/"+name+".lsw",error),"reject "+name);
  need(!error.empty()&&error.find("AUTHORED_CANDIDATE_RAN")==std::string::npos,"reject Unicode metadata before script "+name);
 }
 need(engine.load(directory+"/legacy9.lsw",error),error);need(engine.title()=="Legacy bitmap remains","legacy no-font identity");std::vector<uint8_t> pixels(320*180*4);need(engine.render(pixels.data(),0,error),error);auto legacy=blank();rectangle(legacy,0,0,1,1);compare(pixels,legacy,"legacy9");++renders;
 need(engine.load(directory+"/valid.lsw",error),error);render(engine,0);engine.clear();need(engine.type().empty(),"clear identity");need(!engine.render(pixels.data(),0,error),"clear removes owning VM/fonts");
 std::printf("web_font_Engine PASS renders=%u all_RGBA_checks=%llu private_public_isolation=1 metadata_rejects=8 old_web9=1 unicode_scalars=1 clear_reload=1 compiled_budget_ms=%d literal_rect_oracle=1 Date_override=0\n",renders,checks,LIVESHELL_RUNTIME_BUDGET_MS);
}catch(const std::exception& e){std::fprintf(stderr,"FAIL %s\n",e.what());return 1;}
