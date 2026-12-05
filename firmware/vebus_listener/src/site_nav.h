#pragma once

#define BRAIN_ZERO_LOCALE_SCRIPT \
    "<script src='/ui/language.js' defer></script>"

#ifdef BRAIN_ZERO_INSTALLER
#define BRAIN_ZERO_NEARBY_SCRIPT "<script src='/ui/nearby.js'></script>"
#else
#define BRAIN_ZERO_NEARBY_SCRIPT ""
#endif

// Shared navigation and expired-session handling.
#define BRAIN_ZERO_NAV \
    "<nav class='site-nav' aria-label='Main navigation'>" \
    "<a class='site-brand' href='/' aria-label='brain_zero dashboard'><picture>" \
    "<source media='(prefers-color-scheme: dark)' srcset='/brand/brain-zero-dark.svg'>" \
    "<img src='/brand/brain-zero.svg' alt='brain_zero' width='1200' height='320'></picture></a>" \
    "<div class='site-nav-links'>" \
    "<a href='/'>Overview</a><a href='/ess'>ESS</a><a href='/inverter'>Inverter</a>" \
    "<a href='/charger'>Charger</a><a href='/system'>System</a><a href='/user-admin'>User Admin</a>" \
    "</div></nav>" \
    "<script>(()=>{" \
    "window.bzConfirm=window.bzConfirm||(message=>window.confirm(message));const send=window.fetch.bind(window);let leaving=false;" \
    "window.fetch=async(...args)=>{const r=await send(...args);" \
    "if(r.status===401&&!leaving&&r.url.startsWith(location.origin+'/')){leaving=true;location.reload()}" \
    "return r};" \
    "const nav=document.currentScript.previousElementSibling;" \
    "const path=location.pathname;const parent=" \
    "(['/multi','/diagnostics','/firmware','/settings'].includes(path)||path.startsWith('/settings/'))?'/system':path;" \
    "const tab=Array.from(nav.querySelectorAll('.site-nav-links a')).find(a=>a.pathname===parent);" \
    "if(tab)tab.setAttribute('aria-current',path===parent?'page':'location');" \
    "})();</script>" BRAIN_ZERO_LOCALE_SCRIPT BRAIN_ZERO_NEARBY_SCRIPT
