// End-to-end CPU runtime checks with real locally imported projects. GPL-3.0.
#include "../src/liveshell_content.hpp"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
using Frame=std::array<uint8_t,320*180*4>;
void check(bool b,const std::string&m){if(!b){fprintf(stderr,"FAIL: %s\n",m.c_str());std::exit(1);}}
std::string fixture(const std::string&script){
	std::string json=R"({"version":1,"width":320,"height":180,"title":"Runtime checks","type":"web","assets":[],"web":{"html":"<canvas id='c'></canvas>","properties":{},"scripts":[{"name":"test.js","source":")";
	for(char c:script){if(c=='"'||c=='\\')json+='\\';if(c=='\n')json+="\\n";else json+=c;}
	json+=R"("}]}})";std::string path="work/content-host/runtime-check.lsw";FILE*f=fopen(path.c_str(),"wb");check(f!=nullptr,"fixture file");fwrite("LSWALL01",1,8,f);uint32_t n=static_cast<uint32_t>(json.size());for(int i=0;i<4;++i)fputc((n>>(8*i))&255,f);fwrite(json.data(),1,json.size(),f);fclose(f);return path;
}
int main(int argc,char**argv){
	check(argc>=3,"two imported test projects required");
	for(int p=1;p<=2;++p){
		liveshell_content::Engine e;std::string error;check(e.load(argv[p],error),error);
		Frame first{},last{};check(e.render(first.data(),0,error),error);auto start=std::chrono::steady_clock::now();
		for(int i=1;i<=120;++i){check(e.render(last.data(),i/30.0,error),error);for(size_t a=3;a<last.size();a+=4)check(last[a]==255,"opaque presentation");}
		size_t colored=0;for(size_t i=0;i<last.size();i+=4)colored+=last[i]+last[i+1]+last[i+2]>10;
		double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();printf("%s (%s): %.3f ms/frame, %zu lit pixels\n",e.title().c_str(),e.type().c_str(),ms/120,colored);
		if(argc>3){std::string file=std::string(argv[3])+"-"+std::to_string(p)+".ppm";FILE*f=fopen(file.c_str(),"wb");check(f!=nullptr,"preview output");fprintf(f,"P6\n320 180\n255\n");for(size_t i=0;i<last.size();i+=4)fwrite(last.data()+i,1,3,f);fclose(f);}
		check(first!=last,"imported project must animate: "+e.title());check(colored>20,"nonempty imported image");
		check(!e.load("/nonexistent/wallpaper.lsw",error),"missing content rejects");check(e.render(last.data(),5,error),"failed load preserves old engine");
	}
	liveshell_content::Engine e;std::string error;Frame frame{};
	check(e.load(fixture("if(typeof std!=='undefined'||typeof os!=='undefined'||typeof require!=='undefined')throw Error('OS bridge exposed');var c=document.getElementById('c').getContext('2d');c.fillStyle='green';c.fillRect(0,0,300,150);"),error),error);
	check(e.render(frame.data(),0,error),error);
	check(!e.load(fixture("var c=document.createElement('canvas');c.width=1e99;"),error),"unbounded native canvas rejects");
	check(e.render(frame.data(),0,error),"invalid candidate preserves prior wallpaper");
	check(!e.load(fixture("globalThis.keep=[];for(var i=0;i<3;i++){var c=document.createElement('canvas');c.width=2048;c.height=2048;keep.push(c);}"),error),"native pixel budget rejects retained oversized surfaces");
	check(e.render(frame.data(),0,error),"memory-limited candidate preserves prior wallpaper");
	check(e.load(fixture("setInterval(()=>{while(true){}},1);"),error),error);auto start=std::chrono::steady_clock::now();
	check(!e.render(frame.data(),1,error),"loop interrupt");check(std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()<3,"frame watchdog is bounded");
	e.clear();check(!e.render(frame.data(),0,error),"cleared runtime rejects rendering");
	puts("Imported content runtime and sandbox checks passed.");
}
