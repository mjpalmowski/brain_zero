R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; object-src 'none'; base-uri 'none'; form-action 'self'">
<title>Dashboard · brain_zero</title><link rel="icon" type="image/svg+xml" href="/brand/brain-zero-icon.svg"><link rel="stylesheet" href="/brand/brand.css">
<style>[hidden]{display:none!important}.tab-fields{min-inline-size:0;border:0;margin:0;padding:0}</style></head><body>)HTML"
BRAIN_ZERO_NAV
R"HTML(<script>
const consoleViews=(()=>{
    const views=new Map();
    let current,timer,request;
    function route(path){return path==="/settings"?"/system":path}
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
            if(request===pending){request=null;if(view.interval || view.panel.dataset.ready!=="true")timer=setTimeout(poll,view.interval||5000)}
        }
    }
    function wake(entering=false){
        stop();
        if(!current)return;
        current.panel.dataset.ready="false";
        current.lock(entering);
        if(!document.hidden)void poll();
    }
    function page(path,title,styleName,interval,init){
        const view={path,title,interval,style:document.getElementById(styleName+"-style")};
        view.mount=()=>{
            const lifetime=new AbortController();
            const panel=document.createElement("div");
            panel.id=path.slice(1)+"-view";
            const fields=document.createElement("fieldset");
            fields.className="tab-fields";fields.disabled=true;
            fields.append(document.getElementById(path.slice(1)+"-template").content.cloneNode(true));
            const status=document.createElement("p");
            status.hidden=true;status.setAttribute("role","status");
            panel.append(status,fields);document.getElementById("other-views").append(panel);
            function fetch(url,options={}){
                if(!panel.isConnected || lifetime.signal.aborted)
                    return Promise.reject(new DOMException("Page closed","AbortError"));
                return window.fetch(url,{...options,signal:options.signal||lifetime.signal});
            }
            const controls=init(fields,fetch,lifetime.signal);
            view.panel=panel;
            view.lock=entering=>{fields.disabled=true;controls.lock?.(entering)};
            view.read=async signal=>{
                await controls.read(signal);
                if(!signal.aborted){fields.disabled=false;status.hidden=true}
            };
            view.error=()=>{
                fields.disabled=true;
                status.textContent=window.bzText?.("Controller unavailable")??"Controller unavailable";
                status.hidden=false;
            };
            view.leave=()=>{
                lifetime.abort();
                for(const form of fields.querySelectorAll("form"))form.reset();
                const token=fields.querySelector("#token-value");
                if(token)token.textContent="";
                panel.remove();
                // Release the detached controls and their credentials on every exit.
                view.panel=view.read=view.lock=view.error=view.leave=null;
            };
        };
        views.set(path,view);
    }
    function show(){
        const next=views.get(route(location.pathname));
        if(!next)return;
        const entering=current!==next;
        if(entering){
            stop();
            if(current){
                current.panel.hidden=true;current.style.media="not all";current.leave?.();
            }
            current=next;next.mount?.();
            next.style.media="all";next.panel.hidden=false;
            document.title=next.title?next.title+" · brain_zero":"Dashboard · brain_zero";
            for(const link of document.querySelectorAll(".site-nav-links a")){
                if(link.pathname===next.path)link.setAttribute("aria-current","page");
                else link.removeAttribute("aria-current");
            }
        }
        wake(entering);
        if(location.hash){
            const target=document.getElementById(location.hash.slice(1));
            if(target && next.panel.contains(target))target.scrollIntoView();
        }
    }
    document.addEventListener("click",event=>{
        const link=event.target.closest?.("a[href]");
        if(!link || event.defaultPrevented || event.button!==0 || event.metaKey || event.ctrlKey ||
           event.shiftKey || event.altKey || link.target || link.hasAttribute("download") ||
           link.origin!==location.origin || link.search || !views.has(route(link.pathname)))return;
        event.preventDefault();
        if(link.pathname!==location.pathname || link.hash!==location.hash)history.pushState(null,"",link.pathname+link.hash);
        else if(current)return;
        show();if(!location.hash)window.scrollTo(0,0);
    });
    window.addEventListener("popstate",show);
    window.addEventListener("pagehide",stop);
    window.addEventListener("pageshow",event=>{if(event.persisted)wake()});
    document.addEventListener("visibilitychange",()=>wake());
    return {visible,show,page,register(path,interval,lock,read,error){
        const id=path==="/"?"overview":"ess";
        views.set(path,{path,title:path==="/ess"?"ESS settings":"",interval,lock,read,error,panel:document.getElementById(id+"-view"),style:document.getElementById(id+"-style")});
    }};
})();
</script>)HTML"
#include "dashboard.h"
#include "ess_page.h"
R"HTML(<style id="operating-style" media="not all">)HTML"
#include "operating_style.inc"
R"HTML(</style><style id="settings-style" media="not all">)HTML"
#include "settings_style.inc"
R"HTML(</style><div id="other-views"></div>)HTML"
#include "inverter_page.h"
#include "charger_page.h"
#include "system_view.inc"
#include "admin_view.inc"
R"HTML(<script>consoleViews.show()</script></body></html>)HTML"
