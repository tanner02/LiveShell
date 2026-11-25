// Read-only diagnostic for this native helper's ordinary file visibility. GPL-3.0.
#pragma once
#include <cerrno>
#include <cstddef>
#include <cstdio>

namespace liveshell_gpu_scene {
namespace source_access_detail {
constexpr std::size_t ConfigCap = 8192;
constexpr std::size_t BasenameCap = 80;
enum class Selection { Missing, Valid, Invalid };

inline bool valid_basename(const char* text, std::size_t length) {
    if (!text || length < 5 || length > BasenameCap || text[length-4] != '.' ||
        text[length-3] != 'l' || text[length-2] != 's' || text[length-1] != 'w') return false;
    for (std::size_t i = 0; i < length-4; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

// Complete file bytes only: callers must reject oversized/short reads first.
// Unknown lines are ignored. Empty/missing content is not a selection.
inline Selection parse_config(const char* data, std::size_t size, char (&basename)[81]) {
    basename[0] = 0;
    if ((!data && size) || size > ConfigCap) return Selection::Invalid;
    for (std::size_t i = 0; i < size; ++i) if (data[i] == 0) return Selection::Invalid;
    bool seen = false;
    Selection result = Selection::Missing;
    for (std::size_t at = 0; at < size;) {
        const auto begin = at;
        while (at < size && data[at] != '\n') ++at;
        std::size_t end = at;
        const bool newline = at < size;
        if (newline) ++at;
        if (newline && end > begin && data[end-1] == '\r') --end;
        constexpr char key[] = "content=";
        bool matches = end-begin >= sizeof(key)-1;
        for (std::size_t i = 0; matches && i < sizeof(key)-1; ++i)
            if (data[begin+i] != key[i]) matches = false;
        if (!matches) continue;
        if (seen) { basename[0] = 0; return Selection::Invalid; }
        seen = true;
        const std::size_t length = end-begin-(sizeof(key)-1);
        if (!length) continue;
        const char* name = data+begin+sizeof(key)-1;
        if (!valid_basename(name,length)) { basename[0] = 0; return Selection::Invalid; }
        for (std::size_t i = 0; i < length; ++i) basename[i] = name[i];
        basename[length] = 0;
        result = Selection::Valid;
    }
    return result;
}

inline bool valid_bundle_header(const unsigned char* bytes, std::size_t count, long fileSize) {
    if (!bytes || count != 12 || fileSize < 12 || fileSize > (32L << 20)) return false;
    constexpr char magic[] = "LSWALL01";
    for (std::size_t i = 0; i < 8; ++i) if (bytes[i] != static_cast<unsigned char>(magic[i])) return false;
    const unsigned long length = static_cast<unsigned long>(bytes[8]) |
        (static_cast<unsigned long>(bytes[9]) << 8) | (static_cast<unsigned long>(bytes[10]) << 16) |
        (static_cast<unsigned long>(bytes[11]) << 24);
    return length >= 1 && length <= (4UL << 20) && length <= static_cast<unsigned long>(fileSize-12);
}

enum class ReadStatus { Ok, SeekEnd, Tell, Oversized, SeekStart, ShortRead };
struct ReadResult { ReadStatus status = ReadStatus::Tell; long size = -1; std::size_t bytes = 0; int error = 0; };
// Never closes the borrowed FILE. Reads at most readCap bytes after validating
// total size against totalCap; the caller owns fclose on every branch.
inline ReadResult read_bounded(std::FILE* file, unsigned char* buffer,
                               std::size_t readCap, long totalCap) {
    ReadResult result;
    errno = 0;
    if (std::fseek(file,0,SEEK_END) != 0) { result.status = ReadStatus::SeekEnd; result.error = errno; return result; }
    errno = 0; result.size = std::ftell(file);
    if (result.size < 0) { result.status = ReadStatus::Tell; result.error = errno; return result; }
    if (result.size > totalCap) { result.status = ReadStatus::Oversized; return result; }
    errno = 0;
    if (std::fseek(file,0,SEEK_SET) != 0) { result.status = ReadStatus::SeekStart; result.error = errno; return result; }
    const std::size_t needed = static_cast<unsigned long>(result.size) < readCap ? static_cast<std::size_t>(result.size) : readCap;
    errno = 0; result.bytes = std::fread(buffer,1,needed,file);
    if (result.bytes != needed) { result.status = ReadStatus::ShortRead; result.error = errno; return result; }
    result.status = ReadStatus::Ok; return result;
}
inline const char* status_name(ReadStatus status) {
    switch (status) {
        case ReadStatus::Ok: return "ok";
        case ReadStatus::SeekEnd: return "seek_end_error";
        case ReadStatus::Tell: return "tell_error";
        case ReadStatus::Oversized: return "oversized";
        case ReadStatus::SeekStart: return "seek_start_error";
        case ReadStatus::ShortRead: return "short_read";
    }
    return "invalid";
}
inline void probe_bundle(const char* role, const char* path) {
    errno = 0; std::FILE* file = std::fopen(path,"rb");
    if (!file) { const int error = errno; std::printf("scene_source_access role=%s status=open_error errno=%d\n",role,error); return; }
    unsigned char header[12]{};
    const auto result = read_bounded(file,header,sizeof(header),32L << 20);
    const bool headerOk = result.status == ReadStatus::Ok && valid_bundle_header(header,result.bytes,result.size);
    errno = 0; const int closeResult = std::fclose(file); const int closeError = closeResult ? errno : 0;
    std::printf("scene_source_access role=%s status=%s size=%ld bytes=%zu header_ok=%d errno=%d close_errno=%d\n",
                role,status_name(result.status),result.size,result.bytes,int(headerOk),result.error,closeError);
}
inline Selection probe_small(const char* role, const char* path, bool parse, char (&basename)[81]) {
    basename[0] = 0;
    errno = 0; std::FILE* file = std::fopen(path,"rb");
    if (!file) { const int error = errno; std::printf("scene_source_access role=%s status=open_error errno=%d\n",role,error); return Selection::Missing; }
    unsigned char buffer[ConfigCap]{};
    const auto result = read_bounded(file,buffer,sizeof(buffer),static_cast<long>(ConfigCap));
    errno = 0; const int closeResult = std::fclose(file); const int closeError = closeResult ? errno : 0;
    Selection selected = Selection::Missing;
    if (parse && result.status == ReadStatus::Ok)
        selected = parse_config(reinterpret_cast<const char*>(buffer),result.bytes,basename);
    std::printf("scene_source_access role=%s status=%s size=%ld bytes=%zu errno=%d close_errno=%d parse=%s\n",
                role,status_name(result.status),result.size,result.bytes,result.error,closeError,
                !parse ? "not_requested" : result.status != ReadStatus::Ok ? "skipped" :
                selected == Selection::Valid ? "valid" : selected == Selection::Invalid ? "invalid" : "missing");
    if (selected == Selection::Valid) std::printf("scene_source_access role=config basename=%s\n",basename);
    return selected;
}
} // namespace source_access_detail

// Fixed read-only diagnostic. Failure changes no renderer state and does not
// stop later checks. Parent controls whether/when to call this function.
inline void run_source_access_probe() {
    using namespace source_access_detail;
    const int savedErrno = errno;
    std::printf("scene_source_access event=begin version=1 read_only=1\n");
    probe_bundle("app0","/app0/liveshell-gpu-scene.lsw");
    char basename[81]{};
    const auto selection = probe_small("config","/data/LiveShell/config.txt",true,basename);
    char unused[81]{};
    probe_small("opts","/system_tmp/liveshell/opts.txt",false,unused);
    if (selection == Selection::Valid) {
        constexpr char prefix[] = "/data/LiveShell/video/.content/";
        char path[sizeof(prefix)+BasenameCap]{};
        std::size_t at = 0;
        while (at < sizeof(prefix)-1) { path[at] = prefix[at]; ++at; }
        for (std::size_t i = 0; basename[i]; ++i) path[at++] = basename[i];
        path[at] = 0;
        probe_bundle("selected",path);
    } else std::printf("scene_source_access role=selected status=skipped_no_valid_config_selection\n");
    std::printf("scene_source_access event=end version=1\n");
    errno = savedErrno;
}
} // namespace liveshell_gpu_scene
