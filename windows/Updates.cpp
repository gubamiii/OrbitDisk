#include "Windows.hpp"
#include <roapi.h>
#include <winhttp.h>
#include <windows.data.json.h>
#include <wrl/wrappers/corewrappers.h>

namespace orbit {
namespace {
using namespace ABI::Windows::Data::Json;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;
struct Session {
    HINTERNET handle;
    explicit Session(HINTERNET h):handle(h) {
        if (!handle) throw std::runtime_error(offline);
    }
    Session(const Session&)=delete;
    ~Session() { WinHttpCloseHandle(handle); }
};
struct Runtime {
    Runtime() { require(RoInitialize(RO_INIT_MULTITHREADED)); }
    ~Runtime() { RoUninitialize(); }
};
void valid(HRESULT hr) { if (FAILED(hr)) throw std::runtime_error(badResponse); }
Text field(IJsonObject* item,const wchar_t* name) {
    HString value;
    valid(item->GetNamedString(HStringReference(name).Get(),value.GetAddressOf()));
    unsigned count=0;
    auto data=value.GetRawBuffer(&count);
    return utf8({data,count});
}
}
Release parseRelease(View data) {
    Runtime runtime;
    ComPtr<IJsonValueStatics> json;
    valid(RoGetActivationFactory(HStringReference(L"Windows.Data.Json.JsonValue").Get(),
                                 IID_PPV_ARGS(&json)));
    auto document=wide(data);
    ComPtr<IJsonValue> parsed;
    valid(json->Parse(HStringReference(document.c_str(),unsigned(document.size())).Get(),&parsed));
    ComPtr<IJsonObject> object;
    valid(parsed->GetObject(&object));
    for (auto key:{L"draft",L"prerelease"}) {
        boolean flag=0;
        valid(object->GetNamedBoolean(HStringReference(key).Get(),&flag));
        if (flag) throw std::runtime_error(badResponse);
    }
    auto result=Release::fromTag(field(object.Get(),L"tag_name"));
    ComPtr<IJsonArray> assets;
    valid(object->GetNamedArray(HStringReference(L"assets").Get(),&assets));
    ComPtr<ABI::Windows::Foundation::Collections::IVector<IJsonValue*>> list;
    valid(assets.As(&list));
    UINT32 count=0;
    valid(list->get_Size(&count));
    for (UINT32 i=0;i<count;++i) {
        ComPtr<IJsonObject> item;
        valid(assets->GetObjectAt(i,&item));
        result.asset(field(item.Get(),L"name"),field(item.Get(),L"state"),
                     field(item.Get(),L"browser_download_url"));
    }
    return result;
}
Release latestRelease() {
    Session session(WinHttpOpen(L"OrbitDisk",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    WinHttpSetTimeouts(session.handle,5000,6000,8000,8000);
    Session connection(WinHttpConnect(session.handle,L"api.github.com",INTERNET_DEFAULT_HTTPS_PORT,0));
    Session request(WinHttpOpenRequest(connection.handle,L"GET",wide(latestPath).c_str(),
        nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
    DWORD disable=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_AUTHENTICATION;
    if (!WinHttpSetOption(request.handle,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof(disable)) ||
        !WinHttpSendRequest(request.handle,L"Accept: application/vnd.github+json\r\n",DWORD(-1),
                            WINHTTP_NO_REQUEST_DATA,0,0,0) || !WinHttpReceiveResponse(request.handle,nullptr))
        throw std::runtime_error(offline);
    DWORD code=0,size=sizeof(code);
    WinHttpQueryHeaders(request.handle,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX,&code,&size,WINHTTP_NO_HEADER_INDEX);
    checkStatus(int(code));
    Text data;
    for (;;) {
        char buffer[8192];
        DWORD read=0;
        if (!WinHttpReadData(request.handle,buffer,sizeof(buffer),&read)) throw std::runtime_error(offline);
        if (!read) break;
        if (data.size()+read>1024*1024) throw std::runtime_error(badResponse);
        data.append(buffer,read);
    }
    return parseRelease(data);
}
} // namespace orbit
