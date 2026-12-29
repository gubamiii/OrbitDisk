#pragma once
#include "../../shared/tests/Fixture.hpp"
#include <future>
#include <thread>

namespace orbit {
inline void expect(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
int tests(Window& app,const Text& path) {
    expect(absoluteLocalForm("C:\\") && absoluteLocalForm("D:\\раздел\\folder"),"Local drive path");
    for (auto item:{"C:","C:..","C:\\a\\..\\b","D:\\a:stream","C:\\a\"b","\\\\server\\folder","\\\\?\\C:\\x"})
        expect(!absoluteLocalForm(item),"Non-local or ambiguous path");
    expect(unicodeMatch("Ёлка","ёлка"),"Unicode equivalence");
    auto future=std::async(std::launch::async,[] {
        auto release=parseRelease(R"({"tag_name":"v42.5.0","draft":false,"prerelease":false,
          "assets":[{"name":"OrbitDisk-Windows-x64.exe","state":"uploaded",
          "browser_download_url":"https://github.com/gubamiii/OrbitDisk/releases/download/v42.5.0/OrbitDisk-Windows-x64.exe"}]})");
        expect(release.newer() && release.available,"Windows asset validation");
        auto other=parseRelease(R"({"tag_name":"v42.5.0","draft":false,"prerelease":false,
          "assets":[{"name":"OrbitDisk-Windows-x64.exe","state":"uploaded","browser_download_url":"https://example.org/"}]})");
        expect(!other.available,"Untrusted URL");
        return release;
    });
    auto update=future.get();
    std::puts("PASS paths, Unicode, WinRT JSON and Windows asset selection");
    app.start();
    auto& ui=app.ui;
    if (ui.listing) { ui.listing->stop(); ui.listing.reset(); }
    auto tree=example();
    ui.drives={tree->volume}; ui.reduceMotion=true;
    ui.quick={{"Загрузки",""},{"Рабочий стол",""},{"Документы",""}};
    ui.intro=ui.changed=0;
    auto shot=[&](const wchar_t* name,int w=1150,int h=754) {
        app.renderer->capture(ui,w,h,name);
        for (auto& t:ui.targets)
            expect(t.rect.x>=0 && t.rect.y>=0 && t.rect.x+t.rect.w<=w+1 && t.rect.y+t.rect.h<=h+1,
                   "Button outside of client rectangle");
    };
    auto button=[&](Op op) {
        for (auto it=ui.targets.rbegin();it!=ui.targets.rend();++it)
            if (it->action.op==op && it->action.index==0) return it->rect.center();
        throw std::runtime_error("Missing action");
    };
    shot(L"home.png");
    expect(ui.hit(button(Op::CheckUpdate)).op==Op::CheckUpdate,"Update target");
    ui.update=update;
    ui.clicked(button(Op::CheckUpdate),false,false,1);
    shot(L"update.png",896,588);
    expect(ui.hit(button(Op::Download)).op==Op::Download,"Download target");
    ui.escape(); ui.update={};
    ui.page=Page::Scanning; ui.reduceMotion=false;
    ui.scanPath="C:\\";
    ui.scanning=std::make_shared<Job<std::shared_ptr<Tree>>>();
    ui.scanning->progress.files=254940;
    ui.scanning->progress.folders=22560;
    ui.scanning->progress.bytes=540ull<<30;
    ui.scanning->progress.update("Проекты\\Документация");
    ui.scanOrigin=now();
    shot(L"start.png");
    ui.scanOrigin=now()-2.9;
    shot(L"scan.png");
    app.render();
    std::printf("Windows animation compositor=%d\n",ui.scanComposited);
    ui.scanning->result=tree; ui.scanning->done=true;
    expect(ui.tick() && ui.page==Page::Map && ui.scanFinished,"Immediate transition to map");
    app.render();
    ui.reduceMotion=true; ui.tick();
    shot(L"map.png");
    shot(L"compact.png",896,588);
    expect(ui.hit(button(Op::OpenInFinder)).entry==ui.rows().front(),"Explorer row target");
    expect(ui.hit(button(Op::Report)).op==Op::Report,"Report target");
    ui.clicked(button(Op::Go),false,false,1);
    expect(ui.current->name()=="Проекты","Folder drill down");
    app.render();
    ui.activate({Op::Back});
    expect(ui.current==tree->root,"Map history");
    ui.activate({Op::Search});
    SetWindowTextW(app.input,L"ПРОЕКТЫ");
    auto wait=[&] {
        auto start=now();
        while (ui.filtering || ui.queryAt) {
            ui.tick(); expect(now()-start<5,"Search timed out");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    wait();
    expect(ui.rows().size()==1 && ui.rows().front()->name()=="Проекты","Native search input");
    ui.escape();
    ui.activate({Op::Largest}); wait();
    expect(ui.rows().size()==limit && !ui.rows().front()->directory,"Top 500");
    ui.activate({Op::Help}); shot(L"help.png");
    ui.activate({Op::Fonts}); app.render();
    expect(ui.licenses.size()>8000,"Embedded font licenses");
    std::puts("PASS native controls, fonts, Direct2D, scan, map, layout, search and largest files");
    ui.escape();
    if (!path.empty()) {
        auto jobs=[&] {
            auto start=now();
            const bool shell=bool(ui.revealing);
            double longest=0;
            while (ui.scanning || ui.revealing) {
                MSG message;
                while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
                auto at=now();
                ui.tick();
                longest=std::max(longest,now()-at);
                expect(longest<.5,"Shell or file I/O blocked the interface");
                expect(now()-start<(shell?35:10),"Timed out waiting for filesystem task");
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            if (shell) std::printf("Explorer request %.1f ms, longest interface tick %.3f ms\n",
                                    1000*(now()-start),1000*longest);
        };
        ui.begin(path);
        ui.escape(); jobs();
        expect(ui.page==Page::Map && ui.data==tree,"Cancel restores previous map");
        ui.begin(path); jobs();
        expect(ui.page==Page::Map && ui.data->path==path && ui.current->files==4,"Tree handoff");
        auto child=ui.data->locate("Каталог");
        expect(child!=ui.current && unchanged(*ui.data,child),"Folder ID after scan");
        ui.folder(child);
        ui.activate({Op::Search});
        ui.setQuery("ЁЖ"); wait();
        expect(ui.rows().size()==1 && unchanged(*ui.data,ui.rows()[0]),"File ID after scan");
        expect(ui.data->full(ui.rows()[0])==path+"\\Каталог\\ёж.txt","Full path on Windows");
        std::puts("PASS cancellation, live tree, IDs, Cyrillic names and Explorer paths");
        // Exercise the real shell only on an isolated CI desktop.
        if (GetEnvironmentVariableW(L"GITHUB_ACTIONS",nullptr,0)>1 && GetShellWindow()) {
            ui.notice.clear(); ui.activate({Op::OpenInFinder,child}); jobs();
            expect(ui.notice.empty(),"Explorer directory request failed");
            // Let the first Explorer window finish its asynchronous navigation
            // before sending a second request to the same folder.
            std::this_thread::sleep_for(std::chrono::milliseconds(2250));
            ui.activate({Op::OpenInFinder,ui.rows()[0]}); jobs();
            expect(ui.notice.empty(),"Explorer selection request failed");
            std::puts("PASS Explorer folder and selection requests");
        }
    }
    return 0;
}
} // namespace orbit
