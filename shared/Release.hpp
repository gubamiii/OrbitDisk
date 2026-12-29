#pragma once
#include "Engine.hpp"
#include <optional>

namespace orbit {
inline constexpr View version="1.7.0";
inline constexpr View latestPath="/repos/gubamiii/OrbitDisk/releases/latest";
inline constexpr View releaseBase="https://github.com/gubamiii/OrbitDisk/releases/download/";
#ifdef _WIN32
inline constexpr View installer="OrbitDisk-Windows-x64.exe";
#else
inline constexpr View installer="OrbitDisk-macOS-Apple-Silicon.dmg";
#endif
inline constexpr auto badResponse="GitHub не вернул данные о выпуске. Попробуйте позже.";
inline constexpr auto offline="Не удалось связаться с GitHub. Проверьте подключение к интернету.";

using Version=std::array<unsigned,3>;
inline std::optional<Version> parseVersion(View value) {
    Version parts{};
    for (unsigned i=0;i<parts.size();++i) {
        auto end=value.find('.');
        if ((i==2)!=(end==View::npos)) return {};
        auto field=value.substr(0,end);
        if (field.empty() || field.size()>6 || (field.size()>1 && field.front()=='0')) return {};
        for (char c:field) {
            if (c<'0' || c>'9') return {};
            parts[i]=parts[i]*10+unsigned(c-'0');
        }
        if (end!=View::npos) value.remove_prefix(end+1);
    }
    return parts;
}

// Construct the URL from a stable version and a fixed platform filename.
// Never open a URL supplied by the release, a redirect or release notes.
struct Release {
    Text number;
    bool available=false;
    static Release fromTag(View tag) {
        if (tag.empty() || tag.front()!='v' || !parseVersion(tag.substr(1)))
            throw std::runtime_error(badResponse);
        return {Text(tag.substr(1)),false};
    }
    Text url() const {
        if (!parseVersion(number)) return {};
        return Text(releaseBase)+"v"+number+"/"+Text(installer);
    }
    void asset(View name,View state,View address) {
        if (name==installer && state=="uploaded" && address==url()) available=true;
    }
    bool newer() const { return parseVersion(number)>parseVersion(version); }
};
using ReleaseRequest=Release(*)();
inline void checkStatus(int status) {
    if (status==403 || status==429)
        throw std::runtime_error("GitHub ограничил число запросов. Повторите проверку позже.");
    if (!status || status>=500) throw std::runtime_error(offline);
    if (status!=200) throw std::runtime_error(badResponse);
}
} // namespace orbit
