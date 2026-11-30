R"JS(const $=id=>scope.querySelector("#"+CSS.escape(id));
const tr=s=>window.bzText?.(s)||s;
const fields=id=>$(id).elements;
const write=(id,msg)=>{$(id+'-message').textContent=tr(msg)};
async function api(path,data,signal){
  const r=await fetch('/api/device'+path,data?{method:'POST',body:new URLSearchParams(data),signal:AbortSignal.timeout(10000)}:{cache:'no-store',signal:signal||AbortSignal.timeout(4000)});
  if(r.status===401)throw Error('Sign in');
  const j=await r.json();
  if(!r.ok||j.ok===false)throw Error(j.error||'Request failed');
  return j;
}
function form(id, fn){$(id).addEventListener('submit',async e=>{e.preventDefault();const button=$(id).querySelector('button');button.disabled=true;
  try{await fn(fields(id))}catch(e){write(id,e.message)}finally{button.disabled=id==='wifi'&&fields('wifi').ssid.disabled}})}
)JS"
