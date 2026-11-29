#include "charger_settings.h"
#include <cassert>
#include <cmath>
int main(){
    charger::View v{}; v.available=true; v.status.nominal_voltage=48; v.status.firmware=2623563;
    auto &p=v.status.parameter;
    for(int i=0;i<charger::COUNT;i++){
        p[i].known=p[i].info=true; p[i].scale=i==0?1:-100;
        p[i].minimum=i==0?0:4800; p[i].maximum=i==0?70:6400; p[i].raw=i==0?20:5500;
    }
    charger::Change c{}; char why[160]={};
    assert(charger::power_change(v,3000,52.70f,c,why,sizeof why));
    uint8_t order[charger::COUNT];
    assert(charger::plan(p,c,order,why,sizeof why,charger::Profile::CHARGER,48,2623563)==1);
    assert(order[0]==charger::CURRENT && c.raw[0]==57 && c.expected[0]==20);
    assert(c.raw[1]==5500 && c.raw[2]==5500);
    p[0].raw=57;
    assert(charger::plan(p,c,order,why,sizeof why,charger::Profile::CHARGER,48,2623563)<0);
    assert(charger::power_change(v,3000,52.70f,c,why,sizeof why));
    assert(charger::plan(p,c,order,why,sizeof why,charger::Profile::CHARGER,48,2623563)==0);
    assert(charger::power_change(v,0,52.70f,c,why,sizeof why) && c.raw[0]==0);
    assert(!charger::power_change(v,5000,52.70f,c,why,sizeof why));
    assert(!charger::power_change(v,3000,NAN,c,why,sizeof why));
    assert(!charger::power_change(v,3000,12,c,why,sizeof why));
    assert(charger::power_change(v,3500,53.3f,c,why,sizeof why) && c.raw[0]==66);
    assert(!charger::power_change(v,3501,53.3f,c,why,sizeof why));
    assert(charger::power_change(v,3360,48.0f,c,why,sizeof why) && c.raw[0]==70);
    assert(!charger::power_change(v,3361,48.0f,c,why,sizeof why));
    p[0].maximum=35;
    assert(charger::power_change(v,1865,53.3f,c,why,sizeof why) && c.raw[0]==35);
    assert(!charger::power_change(v,1866,53.3f,c,why,sizeof why));
    p[0].access=1;
    assert(!charger::power_change(v,3000,52.70f,c,why,sizeof why));
}
