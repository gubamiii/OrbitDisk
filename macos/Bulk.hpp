#pragma once
#include "../shared/Engine.hpp"
#include <cstring>

// Wire format of getattrlistbulk(2), options=0. Only present attributes are
// packed. Check the ABI against the target headers in the production build.
// https://github.com/apple-oss-distributions/xnu/blob/main/bsd/man/man2/getattrlistbulk.2
namespace orbit::bulk {
constexpr uint32_t returned=0x80000000u, error=0x20000000u, fileID=0x02000000u,
                   flags=0x40000, type=8, device=2, name=1;
constexpr uint32_t common=returned|error|name|device|type|flags|fileID;
// Match stat(2) on Darwin. st_size is the data fork, st_blocks includes
// all forks and is expressed in 512-byte units. The fields are packed in
// attribute order, so allocation comes before the data length.
constexpr uint32_t mount=4, links=1, allocated=4, dataLength=0x200, file=links|allocated|dataLength;
constexpr uint32_t regular=1, directory=2;
struct Record {
    View label;
    uint32_t err=0,kind=0,bits=0,mountStatus=0,nlink=0;
    int32_t dev=0;
    int64_t length=0,allocation=0;
    uint64_t id=0;
    bool complete=false;
};

class Reader {
    const unsigned char* data;
    size_t pos=0, extent;
public:
    Reader(const unsigned char* p,size_t n):data(p),extent(n) {}
    template<class T> bool take(T& out) {
        if (extent-pos<sizeof(T)) return false;
        // Attributes have four-byte alignment, including most 64-bit values.
        std::memcpy(&out,data+pos,sizeof(T));
        pos+=sizeof(T);
        return true;
    }
    bool decode(Record& r) {
        uint32_t cm,vol,dir,files,forks;
        if (!take(cm) || !take(vol) || !take(dir) || !take(files) || !take(forks) ||
            vol || forks || (dir & ~mount) || (files & ~file) || (cm & ~common)) return false;
        if ((cm & error) && !take(r.err)) return false;
        if (!(cm & name)) return r.err!=0;
        size_t ref=pos;
        int32_t off;
        uint32_t len;
        if (!take(off) || !take(len) || off<8 || size_t(off)>extent-ref) return false;
        const size_t start=ref+size_t(off);
        if (!len || len>extent-start || data[start+len-1]!=0) return false;
        r.label=View(reinterpret_cast<const char*>(data+start),len-1);
        if (!component(r.label)) return false;
        if ((cm & device) && !take(r.dev)) return false;
        if ((cm & type) && !take(r.kind)) return false;
        if ((cm & flags) && !take(r.bits)) return false;
        if ((cm & fileID) && !take(r.id)) return false;
        if ((dir & mount) && !take(r.mountStatus)) return false;
        if ((files & links) && !take(r.nlink)) return false;
        if ((files & allocated) && !take(r.allocation)) return false;
        if ((files & dataLength) && !take(r.length)) return false;
        if (pos>start) return false;
        constexpr auto required=device|type|flags|fileID;
        r.complete=(cm & required)==required && r.id!=0 &&
             (r.kind!=regular || (files==file && r.nlink && r.length>=0 && r.allocation>=0)) &&
             (r.kind!=directory || (dir & mount));
        return true;
    }
};

// Validate an entire page before handing a single entry to the scanner.
inline bool decode(const unsigned char* page,size_t available,int count,std::vector<Record>& out) {
    out.clear();
    if (!page || count<0 || size_t(count)>available/24) return false;
    if (size_t(count)>out.capacity()) out.reserve(size_t(count));
    for (int i=0;i<count;++i) {
        if (available<24) return false;
        uint32_t bytes;
        std::memcpy(&bytes,page,sizeof(bytes));
        if (bytes<24 || bytes>available || (i+1<count && (bytes&7))) return false;
        Record item;
        if (!Reader(page+4,bytes-4).decode(item)) return false;
        out.push_back(item);
        page+=bytes;
        available-=bytes;
    }
    return true;
}
} // namespace orbit::bulk
