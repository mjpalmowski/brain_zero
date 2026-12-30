R"CSS(:root{color-scheme:light dark;--bg:#f5f6f8;--card:#fff;--ink:#1d2430;--muted:#546173;--line:#dce2ea;--a:#2463eb}
@media(prefers-color-scheme:dark){:root{--bg:#101318;--card:#191e25;--ink:#e6e9ee;--muted:#a5afbe;--line:#333d4c;--a:#a0c5ff}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.5 system-ui,sans-serif}
main{max-width:760px;margin:auto;padding:18px 16px 32px}h1{font-size:26px;margin:4px 0 12px}h2{font-size:19px;margin:0 0 12px}h3{font-size:16px;margin:12px 0 4px}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;margin:16px 0;padding:16px}
.config-files{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:2px 16px;align-items:center;background:var(--card);color:var(--a);border:1px solid var(--line);border-inline-start:4px solid currentColor;border-radius:10px;padding:14px 16px;margin-bottom:16px;text-decoration:none}
.config-files strong{font-size:17px}.config-files small{grid-column:1;color:var(--muted);font-size:14px}
.config-files::after{content:'';grid-column:2;grid-row:1/3;width:8px;height:8px;border-block-start:2px solid;border-inline-end:2px solid;transform:rotate(45deg)}
[dir=rtl] .config-files::after{transform:rotate(-45deg)}.config-files:hover strong,.config-files:focus-visible strong{text-decoration:underline}
form{display:grid;gap:8px}form label{display:grid;gap:3px}input,select,button{font:inherit;color:inherit;border:1px solid var(--line);border-radius:6px;padding:8px;background:var(--bg)}
input:not([type=checkbox]),select{width:min(100%,360px)}button{cursor:pointer;width:max-content;max-width:100%}button:disabled{opacity:.55;cursor:default}
a{color:var(--a)}p{margin:6px 0 12px}.note,small{color:var(--muted)}.actions{display:flex;gap:8px;flex-wrap:wrap}.info{overflow-wrap:anywhere}
dl{display:grid;grid-template-columns:minmax(105px,auto) 1fr;gap:3px 10px;margin:8px 0 14px}dd{margin:0;overflow-wrap:anywhere}
.advanced{border-top:1px solid var(--line);margin-top:12px;padding-top:12px}.advanced summary{cursor:pointer;font-weight:600;padding-block:5px}.advanced[open]>summary{margin-bottom:8px}
[hidden]{display:none!important}output{display:block;margin-top:6px;overflow-wrap:anywhere}#token-value{font:14px monospace;direction:ltr;user-select:all}
form label.bz-password-toggle{display:inline-flex;align-items:center;gap:.45em;width:max-content;min-height:28px}
form label.remember{display:flex;align-items:center;gap:.45em;min-height:32px;cursor:pointer}
)CSS"
