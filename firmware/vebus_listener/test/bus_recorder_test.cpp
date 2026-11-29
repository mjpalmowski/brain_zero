#include "bus_recorder.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace bus_recorder;
    Row storage[CAPACITY]{}, batch[BATCH]{};
    Session session;
    session.rows = storage;
    session.start = 100;
    uint8_t p[14]={0xe4}, f[64];
    size_t n=vebus::build_frame(0x83,0x83,0xfe,7,p,sizeof p,f,sizeof f);
    session.observe(f,n,99);
    session.observe(f,n,100);
    assert(session.total==1 && storage[0].offset_us==0 && storage[0].telemetry_bytes==14);
    f[n-2]^=1;
    session.observe(f,n,101);
    assert(session.total==1);
    p[0]=0;
    n=vebus::build_frame(0x8f,0xf7,0xfe,8,p,sizeof p,f,sizeof f);
    for (unsigned i=0;i<CAPACITY+4;i++) session.observe(f,n,102+i);
    session.observe(f,n,100+DURATION_US);
    assert(session.total==CAPACITY+5);
    auto page=session.read(0,100+DURATION_US,batch);
    assert(page.first==5 && page.next==5+BATCH && page.finished);
    assert(batch[0].telemetry_bytes==0 && batch[0].addr0==0x8f);
    page=session.read(session.total-1,100+DURATION_US-1,batch);
    assert(page.next==session.total && !page.finished);
    page=session.read(session.total,100+DURATION_US,batch);
    assert(page.next==page.first && page.finished);
    std::puts("recorder time bounds, filtering, buffer overrun and cursor checks passed");
}
