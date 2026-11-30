#pragma once
#include <pgmspace.h>
static const char OPERATING_CSS[] PROGMEM =
#include "operating_style.inc"
;
static const char OPERATING_JS[] PROGMEM =
"const scope=document;"
#include "operating_controls.inc"
R"JS(loadEssLimits().catch(()=>{});
function startPolling(extra){
    let timer;
    function tick(){clearTimeout(timer);if(document.hidden)return;if(!busy)refresh();extra?.();timer=setTimeout(tick,1000)}
    document.addEventListener('visibilitychange',tick);tick();
})JS";
