R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>brain_zero</title><link rel="icon" type="image/svg+xml" href="/brand/brain-zero-icon.svg"><link rel="stylesheet" href="/brand/brand.css">
<style>[hidden]{display:none!important}</style></head><body>)HTML"
BRAIN_ZERO_NAV
R"HTML(<script>
const consoleViews=(()=>{
    const views=new Map();
    let current,timer,request;
    function visible(path){return !document.hidden && current?.path===path}
    function stop(){
        clearTimeout(timer);
        request?.abort();
        request=null;
    }
    async function poll(){
        const view=current;
        if(!view || !visible(view.path))return;
        const pending=new AbortController();
        request=pending;
        const timeout=setTimeout(()=>pending.abort(),4000);
        try{
            await view.read(pending.signal);
            if(request===pending && !pending.signal.aborted){
                view.panel.dataset.ready="true";
            }
        }catch{
            if(request===pending){view.panel.dataset.ready="false";view.error()}
        }finally{
            clearTimeout(timeout);
            if(request===pending){request=null;timer=setTimeout(poll,view.interval)}
        }
    }
    function wake(entering=false){
        stop();
        if(!current)return;
        current.panel.dataset.ready="false";
        current.lock(entering);
        if(!document.hidden)void poll();
    }
    function show(){
        const next=views.get(location.pathname);
        if(!next)return;
        const entering=current!==next;
        if(entering){
            if(current){current.panel.hidden=true;current.style.media="not all"}
            current=next;
            next.style.media="all";next.panel.hidden=false;
            document.title=next.path==="/ess"?"ESS settings · brain_zero":"brain_zero";
            for(const link of document.querySelectorAll(".site-nav-links a")){
                if(link.pathname===next.path)link.setAttribute("aria-current","page");
                else link.removeAttribute("aria-current");
            }
        }
        wake(entering);
    }
    document.addEventListener("click",event=>{
        const link=event.target.closest?.("a[href]");
        if(!link || event.defaultPrevented || event.button!==0 || event.metaKey || event.ctrlKey ||
           event.shiftKey || event.altKey || link.target || link.hasAttribute("download") ||
           link.origin!==location.origin || link.search || link.hash || !views.has(link.pathname))return;
        event.preventDefault();
        if(link.pathname!==location.pathname)history.pushState(null,"",link.pathname);
        else if(current)return;
        show();window.scrollTo(0,0);
    });
    window.addEventListener("popstate",show);
    window.addEventListener("pagehide",stop);
    window.addEventListener("pageshow",event=>{if(event.persisted)wake()});
    document.addEventListener("visibilitychange",()=>wake());
    return {visible,show,register(path,interval,lock,read,error){
        const id=path==="/"?"overview":"ess";
        views.set(path,{path,interval,lock,read,error,panel:document.getElementById(id+"-view"),style:document.getElementById(id+"-style")});
    }};
})();
</script>)HTML"
#include "dashboard.h"
#include "ess_page.h"
R"HTML(<script>consoleViews.show()</script></body></html>)HTML"
