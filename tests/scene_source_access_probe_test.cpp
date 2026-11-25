#include "../tools/gpu/scene_source_access_probe.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include <limits>
#include <initializer_list>
using namespace liveshell_gpu_scene::source_access_detail;
static Selection parse(const std::string& text,char (&name)[81]) { return parse_config(text.data(),text.size(),name); }
static void parserChecks() {
    char name[81]{};
    assert(parse("content=CatAndBeePuppetPartial.lsw\n",name) == Selection::Valid);
    assert(std::string(name) == "CatAndBeePuppetPartial.lsw");
    for (const std::string& value : std::initializer_list<std::string>{"a.lsw","-.lsw","_.lsw","012AZaz_-.lsw",std::string(76,'A')+".lsw"}) {
        assert(valid_basename(value.data(),value.size()));
        assert(parse("content="+value,name) == Selection::Valid && std::string(name) == value);
        assert(parse("unknown=ignored\r\ncontent="+value+"\r\nignored\r\n",name) == Selection::Valid);
    }
    for (const std::string& value : std::initializer_list<std::string>{".lsw","a.LSW","a.ls","a.lswx","../a.lsw","a/b.lsw","a\\b.lsw"," a.lsw","a .lsw","a..lsw","a\r.lsw",std::string(77,'a')+".lsw",std::string("\x80")+".lsw"}) {
        assert(!valid_basename(value.data(),value.size()));
        assert(parse("content="+value,name) == Selection::Invalid && !name[0]);
    }
    for (const auto* text : {"", "unknown=value", "content=", "content=\n", "content=\r\n", "cont", "Content=a.lsw\n"})
        assert(parse(text,name) == Selection::Missing && !name[0]);
    for (const auto* text : {"content=a.lsw\ncontent=b.lsw\n", "content=\ncontent=a.lsw", "content=a.lsw\ncontent=", "content=a.lsw\ncontent=a.lsw"})
        assert(parse(text,name) == Selection::Invalid && !name[0]);
    assert(parse(std::string("content=a.lsw\0ignored",21),name) == Selection::Invalid && !name[0]);
    assert(parse(std::string("unknown=\0\ncontent=a.lsw",23),name) == Selection::Invalid && !name[0]);
    assert(parse("content=a.lsw\r",name) == Selection::Invalid && !name[0]); // Incomplete CRLF.
    assert(parse("content=Cat.ls",name) == Selection::Invalid && !name[0]); // Incomplete basename.
    assert(parse("content=Cat.lsw",name) == Selection::Valid); // Complete final line without newline.
    assert(parse_config(nullptr,0,name) == Selection::Missing && !name[0]);
    assert(parse_config(nullptr,1,name) == Selection::Invalid && !name[0]);
    std::string bounded="content=a.lsw\n";bounded.resize(ConfigCap,'x');
    assert(parse(bounded,name) == Selection::Valid);
    bounded.push_back('x');assert(parse(bounded,name) == Selection::Invalid && !name[0]);
    for (int i=0;i<1000;++i) {
        assert(parse("content=a.lsw",name) == Selection::Valid);
        assert(parse("content=../b.lsw",name) == Selection::Invalid && !name[0]);
    }
}
static void setLength(unsigned char (&header)[12],unsigned long n) {
    for(int i=0;i<4;++i)header[8+i]=static_cast<unsigned char>(n>>(8*i));
}
static void headerChecks() {
    unsigned char header[12]{'L','S','W','A','L','L','0','1',1,0,0,0};
    assert(valid_bundle_header(header,12,13));
    assert(valid_bundle_header(header,12,32L<<20));
    assert(!valid_bundle_header(header,12,12));
    assert(!valid_bundle_header(header,12,-1));
    assert(!valid_bundle_header(header,12,(32L<<20)+1));
    assert(!valid_bundle_header(header,11,13));
    assert(!valid_bundle_header(header,13,13));
    assert(!valid_bundle_header(nullptr,12,13));
    setLength(header,0);assert(!valid_bundle_header(header,12,13));
    setLength(header,4UL<<20);assert(valid_bundle_header(header,12,(4L<<20)+12));
    assert(!valid_bundle_header(header,12,(4L<<20)+11));
    setLength(header,(4UL<<20)+1);assert(!valid_bundle_header(header,12,32L<<20));
    setLength(header,0xffffffffUL);assert(!valid_bundle_header(header,12,32L<<20));
    setLength(header,1);header[0]='X';assert(!valid_bundle_header(header,12,13));
}
static void fileChecks(const std::string& folder) {
    const auto path=folder+"/bounded-reader.bin";
    auto* file=std::fopen(path.c_str(),"w+b");assert(file);
    const unsigned char content[16]{'L','S','W','A','L','L','0','1',4,0,0,0,1,2,3,4};
    assert(std::fwrite(content,1,sizeof(content),file)==sizeof(content));
    unsigned char destination[17]{};destination[12]=99;
    auto read=read_bounded(file,destination,12,32L<<20);
    assert(read.status==ReadStatus::Ok && read.bytes==12 && read.size==16);
    assert(valid_bundle_header(destination,read.bytes,read.size) && destination[12]==99);
    assert(std::fclose(file)==0);
    file=std::fopen(path.c_str(),"rb");assert(file);
    destination[0]=77;read=read_bounded(file,destination,sizeof(destination),15);
    assert(read.status==ReadStatus::Oversized && read.bytes==0 && read.size==16 && destination[0]==77);
    assert(std::fclose(file)==0);
    file=std::fopen(path.c_str(),"wb");assert(file);
    assert(std::fwrite(content,1,sizeof(content),file)==sizeof(content));
    read=read_bounded(file,destination,sizeof(destination),32L<<20);
    assert(read.status==ReadStatus::ShortRead && read.bytes==0 && read.error!=0);
    assert(std::fclose(file)==0);
    file=std::fopen(path.c_str(),"w+b");assert(file);
    const std::string exact(ConfigCap,'x');assert(std::fwrite(exact.data(),1,exact.size(),file)==exact.size());
    unsigned char buffer[ConfigCap]{};read=read_bounded(file,buffer,sizeof(buffer),ConfigCap);
    assert(read.status==ReadStatus::Ok && read.bytes==ConfigCap && read.size==static_cast<long>(ConfigCap));
    assert(std::fseek(file,0,SEEK_END)==0 && std::fwrite("x",1,1,file)==1);
    buffer[0]=55;read=read_bounded(file,buffer,sizeof(buffer),ConfigCap);
    assert(read.status==ReadStatus::Oversized && read.bytes==0 && buffer[0]==55);
    assert(std::fclose(file)==0);
    file=std::fopen(path.c_str(),"w+b");assert(file);
    read=read_bounded(file,buffer,sizeof(buffer),ConfigCap);
    assert(read.status==ReadStatus::Ok && read.size==0 && read.bytes==0);
    assert(std::fclose(file)==0);
}
int main(int argc,char**argv) {
    assert(argc==2);parserChecks();headerChecks();fileChecks(argv[1]);
    // Never call run_source_access_probe(): host tests use only their own scratch.
    std::cout<<"source access probe host tests passed\n";
}
