#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wrl/client.h>
#include "../shared/Interface.hpp"

namespace orbit {
using Microsoft::WRL::ComPtr;
using Wide=std::wstring;
using WideView=std::wstring_view;

inline Wide wide(View text) {
    if (text.empty() || text.size()>INT_MAX) return {};
    auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0);
    Wide out(n,0);
    if (n) MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),out.data(),n);
    return out;
}
inline Text utf8(WideView text) {
    if (text.empty() || text.size()>INT_MAX) return {};
    auto n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0,nullptr,nullptr);
    Text out(n,0);
    if (n) WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),out.data(),n,nullptr,nullptr);
    return out;
}

inline View resource(int id) {
    auto module=GetModuleHandleW(nullptr);
    auto info=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);
    auto data=info?LoadResource(module,info):nullptr;
    if (!data) throw std::runtime_error("Не удалось прочитать ресурсы OrbitDisk.");
    return {static_cast<const char*>(LockResource(data)),SizeofResource(module,info)};
}
inline void require(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error("Ошибка Windows "+std::to_string(unsigned(hr)));
}
void showInExplorer(const FinderItem& item);
Release latestRelease();
Release parseRelease(View data);
} // namespace orbit
