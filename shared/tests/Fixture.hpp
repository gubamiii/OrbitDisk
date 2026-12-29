#pragma once
#include "../Interface.hpp"

namespace orbit {
inline std::shared_ptr<Tree> example() {
    constexpr Bytes GB=1ull<<30;
#ifdef _WIN32
    auto t=std::make_shared<Tree>("C:\\","Windows (C:)",1);
    t->volume={t->path,"Windows (C:)","NTFS",953*GB,256*GB};
#else
    auto t=std::make_shared<Tree>("/System/Volumes/Data","Данные Mac",1);
    t->volume={t->path,"Данные Mac","APFS",953*GB,256*GB};
#endif
    auto& a=*t->shards[0];
    unsigned id=4;
    int serial=0;
    std::function<void(Folder*,Bytes,int)> fill=[&](Folder* f,Bytes size,int depth) {
        int count=depth?(4+int(id%4)):1;
        Bytes remain=size;
        for (int i=0;i<count;++i) {
            Bytes n=i==count-1?remain:remain*(27+id%36)/100;
            remain-=n;
            auto label=std::to_string(++serial);
            if (depth && (i==0 || i==2 || i==4)) fill(a.directory(f,"Папка "+label,id++),n,depth-1);
            else a.file(f,"Материалы — "+label+".tiff",n+321,n,id++);
        }
    };
    for (auto [name,n] : std::vector<std::pair<Text,int>>{
        {"Проекты",170},{"Библиотека моделей",96},{"Визуализации",78},{"Архив",53},{"Фотографии",37},
        {"Загрузки",28},{"Документы",14},{"Музыка",7},{"Обмен",4},{"Книги",3},{"Рабочий стол",2},{"Прочее",1}}) {
        auto d=a.directory(t->root,name,id++);
        if (name=="Проекты") {
            Bytes remain=GB*n;
            for (auto [v,p]:std::vector<std::pair<Text,int>>{{"Отель",43},{"Жилой квартал",22},{"Генплан",14},
                 {"Павильон",8},{"Детский сад",6},{"Конкурсы",4},{"Эскизы",3}}) {
                Bytes bytes=p==3?remain:GB*n*p/100;
                fill(a.directory(d,v,id++),bytes,2); remain-=bytes;
            }
        } else fill(d,n*GB,3);
    }
    t->errors=3; t->skipped=29; t->problems.push_back({"/Examples/Закрыто",13});
    t->seconds=1.38;
    Stop stop{false};
    t->finish(stop);
    return t;
}
} // namespace orbit
