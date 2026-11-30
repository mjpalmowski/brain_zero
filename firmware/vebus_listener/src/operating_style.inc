R"CSS(
:root{color-scheme:light dark;--bg:#f5f6f8;--card:#fff;--ink:#1d2430;--line:#e2e5ea;--muted:#687180;--a:#2463eb}
@media(prefers-color-scheme:dark){:root{--bg:#101318;--card:#191e25;--ink:#e6e9ee;--line:#29303a;--muted:#98a2ae;--a:#6ea8fe}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.5 system-ui,sans-serif}main,header{max-width:850px;margin:auto;padding:16px}header{display:flex;flex-wrap:wrap;align-items:baseline;gap:8px 18px}h1{font-size:20px;margin:0}h2{font-size:16px;margin:0 0 12px}a{color:var(--a)}section{border:1px solid var(--line);border-radius:10px;background:var(--card);padding:18px;margin-bottom:16px}.row{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin:14px 0}.row label{flex:1 1 220px}select,input,button{font:inherit;color:inherit;background:var(--bg);border:1px solid var(--line);border-radius:6px;padding:7px 10px}input{width:100px}button{cursor:pointer}button:disabled{opacity:.45;cursor:default}.muted{font-size:13px;color:var(--muted)}#feedback{min-height:1.5em;overflow-wrap:anywhere}output{font-weight:600}.error{color:#d34836}
section summary{cursor:pointer;font-size:16px;font-weight:600}section details[open]>summary{margin-bottom:12px}footer{color:var(--muted);font-size:13px}
#support-fields{border:0;padding:0;margin:0;min-width:0}#support-fields .row{margin-bottom:4px}#support-fields p{margin-top:0}#support-fields details{margin:12px 0}
.aux-reading{float:inline-start;margin:0;margin-inline-end:.8em;line-height:2}
.aux-info summary{display:flow-root list-item;width:fit-content;list-style-position:inside;color:var(--a);font-size:14px;line-height:2}
.aux-info .contact-guide{clear:both;max-width:55ch;font-size:14px}
.contact-guide p{margin:.5em 0}.contact-guide table{border-collapse:collapse}
.contact-guide th,.contact-guide td{padding:.25em .75em;text-align:start;border-bottom:1px solid var(--line)}
)CSS"
