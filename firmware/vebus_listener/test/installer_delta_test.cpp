#include "../src/installer_delta.h"
#include <assert.h>
#include <vector>
#include <random>
#include <algorithm>
int main(){
    std::mt19937 random(42);
    for(unsigned i=0;i<1500;++i){
        std::vector<uint8_t> base(100+random()%3900);
        for(auto &b:base)b=random()%32;
        auto model=base;
        size_t where=random()%model.size();
        switch(i%3){
            case 0:model.insert(model.begin()+where,30,uint8_t(random()));break;
            case 1:model.erase(model.begin()+where,model.begin()+std::min(model.size(),where+30));break;
            default:for(unsigned j=0;j<10;++j)model[random()%model.size()]=random();break;
        }
        uint16_t index[512];std::vector<uint8_t> packed(model.size());
        size_t n=installer_delta::pack(base.data(),base.size(),model.data(),model.size(),packed.data(),packed.size(),index);
        if(!n)continue; // a full snapshot is the bounded fallback
        std::vector<uint8_t> output;
        for(size_t p=0;p<n;){
            size_t count=packed[p++];
            if(count){assert(p+count<=n);output.insert(output.end(),packed.begin()+p,packed.begin()+p+count);p+=count;}
            else{
                assert(p+4<=n);size_t off=packed[p]|packed[p+1]<<8;count=packed[p+2]|packed[p+3]<<8;p+=4;
                assert(count && off+count<=base.size());output.insert(output.end(),base.begin()+off,base.begin()+off+count);
            }
        }
        assert(model==output);
    }
}
