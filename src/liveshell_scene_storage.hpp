// Persistent wallpaper storage records. Paths and byte limits are chosen by the host.
#pragma once

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace liveshell_scene_storage {
inline constexpr std::size_t maxBytes=100u*1024;

inline bool read(const std::string& path,std::string& snapshot,std::size_t byteLimit=maxBytes) {
    const int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return errno==ENOENT;

    struct stat status{};
    bool ok=fstat(fd,&status)==0&&S_ISREG(status.st_mode)&&
        status.st_size>=0&&static_cast<std::size_t>(status.st_size)<=byteLimit;
    std::array<char,4096> buffer{};
    std::string contents;
    while(ok){
        const ssize_t count=::read(fd,buffer.data(),buffer.size());
        if(count<0&&errno==EINTR)continue;
        if(count<=0){ok=count==0;break;}
        if(contents.size()+static_cast<std::size_t>(count)>byteLimit){ok=false;break;}
        contents.append(buffer.data(),static_cast<std::size_t>(count));
    }
    close(fd);
    if(ok)snapshot.swap(contents);
    return ok;
}

inline bool write(const std::string& path,const std::string& snapshot,std::size_t byteLimit=maxBytes) {
    if(snapshot.empty()||snapshot.size()>byteLimit)return false;
    std::string temporary=path+".XXXXXXXX";
    const int fd=mkstemp(temporary.data());
    if(fd<0)return false;

    std::size_t written=0;
    while(written<snapshot.size()){
        const ssize_t count=::write(fd,snapshot.data()+written,snapshot.size()-written);
        if(count<0&&errno==EINTR)continue;
        if(count<=0)break;
        written+=static_cast<std::size_t>(count);
    }
    const bool synced=written==snapshot.size()&&fsync(fd)==0;
    const bool closed=close(fd)==0;
    if(synced&&closed&&rename(temporary.c_str(),path.c_str())==0)return true;
    unlink(temporary.c_str());
    return false;
}
}
