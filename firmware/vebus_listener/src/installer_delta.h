#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
namespace installer_delta {
// Return zero when a full model is smaller. Each instruction is either a literal
// (1..255 bytes) or a copy (zero, 16-bit source offset, 16-bit count).
inline size_t pack(const uint8_t *before,size_t oldSize,const uint8_t *now,size_t size,
                   uint8_t *out,size_t capacity,uint16_t (&index)[512]){
    if(oldSize<6 || oldSize>65535 || size<6 || size>65535)return 0;
    memset(index,0xff,sizeof index);
    auto key=[](const uint8_t *p)->unsigned {
        uint32_t value;memcpy(&value,p,sizeof value);
        return (value*2654435761u)>>23;
    };
    for(size_t i=0;i+6<=oldSize;++i)index[key(before+i)]=uint16_t(i);
    size_t pos=0,used=0,literal=0;
    auto flush=[&](){
        while(literal<pos){
            const size_t n=pos-literal>255?255:pos-literal;
            if(used+n+1>capacity)return false;
            out[used++]=uint8_t(n);memcpy(out+used,now+literal,n);used+=n;literal+=n;
        }
        return true;
    };
    while(pos+6<=size){
        size_t offset=index[key(now+pos)],count=0;
        while(offset+count<oldSize && pos+count<size && before[offset+count]==now[pos+count])++count;
        if(count<6){++pos;continue;}
        if(!flush() || used+5>capacity)return 0;
        out[used++]=0;out[used++]=uint8_t(offset);out[used++]=uint8_t(offset>>8);
        out[used++]=uint8_t(count);out[used++]=uint8_t(count>>8);
        pos+=count;literal=pos;
    }
    pos=size;return flush()?used:0;
}
}
