// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstddef>

namespace sphaira::ui::nexusview {
inline constexpr std::size_t Columns=1, Rows=6, PageSize=Columns*Rows;
struct Rect { float x,y,w,h; };
// Nexus Bacán, Inicio en tablero: 0 Pasar juegos al USB (grande, a la izquierda),
// a la derecha 2 Tus juegos y 1 NSP y XCI, y abajo 3 Instalar, 4 Archivos y 5 Más.
// Con un aviso abajo el tablero termina más arriba.
inline constexpr float HomeBottom(bool aviso){return aviso?566.f:632.f;}
inline constexpr Rect HomeCard(std::size_t i,bool aviso=false){
    const float b=HomeBottom(aviso),extra=632.f-b,tj=208.f-extra*0.6f,nsp=208.f-extra*0.4f;
    if(i==0)return {54.f,116.f,580.f,b-116.f};
    if(i==2)return {646.f,116.f,580.f,tj};
    if(i==1)return {646.f,128.f+tj,580.f,nsp};
    return {646.f+float(i-3)*198.f,b-76.f,184.f,76.f};
}
inline constexpr std::size_t HomeCount=6;
// Cruceta en el tablero (dx: ← →, dy: ↑ ↓).
inline constexpr std::size_t HomeMove(std::size_t i,int dx,int dy){
    if(dx<0){if(i==1||i==2||i==3)return 0;if(i==4)return 3;if(i==5)return 4;return i;}
    if(dx>0){if(i==0)return 2;if(i==3)return 4;if(i==4)return 5;return i;}
    if(dy<0){if(i==1)return 2;if(i>=3)return 1;return i;}
    if(dy>0){if(i==2)return 1;if(i==1)return 3;return i;}
    return i;
}
inline constexpr std::size_t MoreCount=6,MoreColumns=3;
inline constexpr Rect MoreCard(std::size_t index){return {54.f+(index%MoreColumns)*394.f,174.f+(index/MoreColumns)*210.f,374.f,192.f};}
inline constexpr std::size_t MoreVertical(std::size_t index,bool down){
    return down?(index+MoreColumns<MoreCount?index+MoreColumns:index):(index>=MoreColumns?index-MoreColumns:index);
}
inline constexpr std::size_t PageStart(std::size_t selected) { return selected/PageSize*PageSize; }
inline constexpr Rect Card(std::size_t index) {
    const auto slot=index%PageSize;
    return {54.f,164.f+slot*72.f,748.f,66.f};
}
inline constexpr Rect DetailPanel() { return {822.f,164.f,404.f,426.f}; }
inline constexpr Rect PrimaryAction() { return {842.f,518.f,364.f,52.f}; }
inline constexpr std::size_t Vertical(std::size_t selected,std::size_t count,bool down) {
    if(!count)return 0;
    selected=std::min(selected,count-1);
    if(!down)return selected>=Columns?selected-Columns:selected;
    const auto next_row=(selected/Columns+1)*Columns;
    return next_row<count?std::min(selected+Columns,count-1):selected;
}
}
