// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstddef>

namespace sphaira::ui::nexusview {
inline constexpr std::size_t Columns=1, Rows=6, PageSize=Columns*Rows;
struct Rect { float x,y,w,h; };
// Nexus Bacán, inicio nuevo: 0 Jugar desde el USB, 1 Liberar la SD (las dos grandes)
// y abajo 2 Tus juegos, 3 Instalar, 4 Archivos, 5 Más.
inline constexpr Rect HomeCard(std::size_t index) {
    if(index==0)return {54.f,116.f,700.f,384.f};
    if(index==1)return {770.f,116.f,456.f,384.f};
    return {54.f+(index-2)*296.f,512.f,284.f,56.f};
}
inline constexpr std::size_t HomeCount=6;
inline constexpr std::size_t HomeVertical(std::size_t index,bool down) {
    if(down)return index==0?2:index==1?4:index;
    return index<2?index:index<4?0:1;
}
inline constexpr std::size_t HomeHorizontal(std::size_t index,bool right) {
    if(index<2)return right?1:0;
    return right?std::min<std::size_t>(index+1,HomeCount-1):(index>2?index-1:2);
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
