// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Nexus Bacán: las últimas carpetas abiertas en Archivos, para el panel del Inicio.
#include <cstdio>
#include <string>
#include <vector>
namespace nexus::recientes {
struct Carpeta{bool usb{};std::string path;};
inline constexpr const char* kArchivo="sdmc:/config/nexusmanager/carpetas-recientes.txt";
inline constexpr size_t kMax=4;
inline std::vector<Carpeta> Cargar(){
    std::vector<Carpeta> out;
    if(FILE* f=std::fopen(kArchivo,"rb")){
        char l[600];
        while(out.size()<kMax&&std::fgets(l,sizeof(l),f)){
            std::string t(l);while(!t.empty()&&(t.back()=='\n'||t.back()=='\r'))t.pop_back();
            if(t.size()>2&&(t[0]=='U'||t[0]=='S')&&t[1]==' '&&t[2]=='/')out.push_back({t[0]=='U',t.substr(2)});
        }
        std::fclose(f);
    }
    return out;
}
// Al entrar a una subcarpeta reemplaza a la de arriba: queda la más honda, no todo el camino.
inline void Anotar(bool usb,const std::string& path){
    if(path.empty()||path=="/"||path.size()>500)return;
    auto lista=Cargar();
    std::erase_if(lista,[&](const Carpeta& c){return c.usb==usb&&(c.path==path||path.starts_with(c.path+"/"));});
    lista.insert(lista.begin(),{usb,path});
    if(lista.size()>kMax)lista.resize(kMax);
    if(FILE* f=std::fopen(kArchivo,"wb")){for(const auto& c:lista)std::fprintf(f,"%c %s\n",c.usb?'U':'S',c.path.c_str());std::fclose(f);}
}
}
