R"JS(const $=id=>scope.querySelector("#"+CSS.escape(id));let state, busy=false, refreshing=false, feedbackUntil=0, feedbackId=null;
const t=text=>typeof text==='string'?(window.bzText?.(text)??text):text;
const fmt=(template,values)=>window.bzFormat?.(template,values)??template.replace(/\{(\w+)\}/g,(match,key)=>values[key]??match);
function feedback(id,message,failed=false){const el=$(id);el.hidden=!message;el.textContent=t(message);el.className=failed?'error':''}
async function refresh(signal){if(refreshing)return false;refreshing=true;try{const r=await fetch('/api/inverter',{cache:'no-store',signal});if(!r.ok)throw Error('Inverter status unavailable');const next=await r.json();if(signal?.aborted)return false;state=next;paintOperating(state);
$('availability').textContent=t(state.reason);
if(feedbackId && Date.now()>feedbackUntil)feedback(feedbackId,state.command.state==='idle'?'':state.command.message,state.command.state==='failed');
return true;
}catch(e){if(typeof acDisplay==='function')acDisplay(null);if(typeof pvDisplay==='function')pvDisplay(null);if(typeof showPowerAssist==='function')showPowerAssist(false);const relay=$('aux-relay');if(relay)relay.textContent=t('Unknown');$('availability').textContent=fmt('Connection lost. {reason}',{reason:t(e.message)});scope.querySelectorAll('main button:not(form[data-setting] button):not(#grid-support button)').forEach(b=>b.disabled=true);return false}finally{refreshing=false}}
async function command(key,value,target='feedback'){busy=true;feedbackId=target;scope.querySelectorAll('main button:not(form[data-setting] button):not(#grid-support button)').forEach(b=>b.disabled=true);try{const r=await fetch('/api/inverter',{method:'POST',body:new URLSearchParams({[key]:value})});const j=await r.json();feedback(target,j.message||j.error,!r.ok);feedbackUntil=Date.now()+2000}catch(e){feedback(target,e.message,true);feedbackUntil=Date.now()+5000}finally{busy=false;await refresh()}}
async function readEssSettings(signal){
    const response=await fetch('/api/ess',{cache:'no-store',signal});
    if(!response.ok)throw Error();
    const {settings,limits,status}=await response.json();
    return {...settings,limits,ess_layout:status.ess_layout};
}
function bindEssLimit(form){
    const input=form.querySelector('input'), button=form.querySelector('button');
    const status=form.querySelector('[role=status]').id;
    const key=form.dataset.setting, scale=key==='charge_input_da'?10:1;
    form.onsubmit=async event=>{
        event.preventDefault();
        if(input.disabled||!form.reportValidity())return;
        const value=input.value===''?-1:Math.round(input.valueAsNumber*scale);
        input.dataset.saving='1';input.disabled=button.disabled=true;
        try{
            if(key==='max_charge'){
                await saveChargePower(value,status);
            }else{
                const response=await fetch('/api/ess',{method:'POST',body:new URLSearchParams({[key]:value})});
                const result=await response.json();
                if(!response.ok||!result.ok)throw Error(result.error||'Could not verify the save. Reload to check the settings.');
            }
            const saved=await readEssSettings();
            if(saved[key]!==value)throw Error('Could not verify the save. Reload to check the settings.');
            feedback(status,key==='charge_input_da'&&saved.ess_layout==='absent'?'Saved for when ESS is installed.':'Saved');
        }catch(error){feedback(status,error.message||'Could not verify the save. Reload to check the settings.',true)}
        finally{delete input.dataset.saving;input.disabled=button.disabled=key==='charge_input_da'&&!input.hasAttribute('max')}
    };
}
const limitForms=Array.from(scope.querySelectorAll('form[data-setting]'));
limitForms.forEach(bindEssLimit);
async function loadEssLimits(signal){
    if(!limitForms.length)return;
    const settings=await readEssSettings(signal);
    if(signal?.aborted)return;
    for(const form of limitForms){
        const input=form.querySelector('input'),button=form.querySelector('button');
        const key=form.dataset.setting,scale=key==='charge_input_da'?10:1;

        const value=settings[key];
        if(!Number.isInteger(value)||value < -1)throw Error();
        if(key==='charge_input_da' && settings.limits.input_da>=0)input.max=settings.limits.input_da/scale;
        input.value=value<0?'':value/scale;
        input.dataset.loaded='1';
        input.disabled=button.disabled=key==='charge_input_da'&&!input.hasAttribute('max');
    }
}
)JS"
