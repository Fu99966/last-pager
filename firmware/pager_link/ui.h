#pragma once
#include <Arduino.h>

// Self-contained HTML. Device data is inserted as text, never as markup.
static const char kPage[] PROGMEM = R"PAGE(<!doctype html>
<html lang="zh-CN"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="format-detection" content="telephone=no">
<meta name="referrer" content="no-referrer">
<meta name="theme-color" content="#f6f7f3">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; connect-src 'self'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; base-uri 'none'; form-action 'none'">
<title>联系人 · 最后一台 BB 机</title>
<style>
*{box-sizing:border-box}
:root{--ink:#172725;--muted:#526460;--line:#d5ded8;--accent:#00695e;--warn:#a53b20}
body{margin:0;background:#f6f7f3;color:var(--ink);font:16px/1.5 -apple-system,BlinkMacSystemFont,"PingFang SC","Microsoft YaHei",sans-serif}
main{max-width:516px;margin:auto;padding:calc(18px + env(safe-area-inset-top)) 20px calc(28px + env(safe-area-inset-bottom))}
header,.row,.who,.identity{display:flex;align-items:center}
header,.row,.who{justify-content:space-between;gap:8px}
header{padding-bottom:18px;border-bottom:1px solid var(--line)}
.identity{gap:10px;font-size:14px;font-weight:650}
#status{font-size:13px;color:var(--muted)}
#status:before{display:inline-block;width:7px;height:7px;border-radius:50%;background:currentColor;content:"";margin-right:6px;vertical-align:2px}
#status.on{color:var(--accent)}
#status.off,#error{color:var(--warn)}
h1{font-size:25px;line-height:1.35;margin:26px 0 6px}
h2{font-size:18px;margin:25px 0 14px}
p{color:var(--muted);margin:0;font-size:14px}
#list{margin-top:17px;background:white;border-radius:14px;overflow:hidden}
button,input{font:inherit;color:inherit}
button{cursor:pointer;border:none;background:none;touch-action:manipulation;min-height:46px}
button:active:not(:disabled){background:#edf3ef}
button:focus-visible,input:focus{outline:2px solid var(--accent);outline-offset:-2px}
.who{width:100%;min-height:70px;text-align:left;padding:12px 16px;border-top:1px solid #e5ebe7}
.who:first-child{border-top:none}
.who span{overflow-wrap:anywhere}
.who small{display:block;font-size:13px;color:var(--muted);font-variant-numeric:tabular-nums;margin-top:1px}
.who b{font-size:14px;font-weight:500;color:var(--muted);white-space:nowrap}
.who[aria-pressed=true]{background:#e1efe8;cursor:default}
.who[aria-pressed=true] b{font-weight:650;color:var(--accent)}
.who[aria-pressed=true] b:before{content:"";display:inline-block;width:10px;height:5px;border:solid currentColor;border-width:0 0 2px 2px;transform:translateY(-3px) rotate(-45deg);margin-right:7px}
label{font-size:14px;display:block;margin-bottom:14px;font-weight:550}
input{display:block;font-size:16px;font-weight:400;border:1px solid #bccbc4;background:white;border-radius:10px;width:100%;height:48px;padding:0 13px;margin-top:7px}
input::placeholder{color:#67756f}
#save{width:100%;border-radius:11px;background:var(--ink);color:white;font-weight:600;margin-top:6px;padding:12px}
#save:active:not(:disabled){background:var(--accent)}
#save:disabled,.who:disabled[aria-pressed=false]{opacity:.52;cursor:default}
#retry{color:var(--accent);font-size:14px;font-weight:600;min-width:60px}
#error:not(:empty),#notice:not(:empty){margin-top:12px;overflow-wrap:anywhere}
#notice{color:var(--accent)}
footer{border-top:1px solid var(--line);margin-top:26px;padding-top:17px}
footer p{font-size:13px}
@media(max-width:355px){main{padding-left:15px;padding-right:15px}.identity{gap:6px;font-size:13px}#status{font-size:12px}}
</style></head>
<body><main>
<header><div class="identity"><svg width="36" height="28" viewBox="0 0 36 28" aria-hidden="true" shape-rendering="crispEdges">
<path fill="#172725" d="M4 3h18V1h7v2h3v2h2v19h-2v2H4v-2H2V5h2z"/>
<path fill="#d1e8bd" d="M5 6h26v12H5z"/>
<path fill="#172725" d="M8 9h2V8h2v1h2V8h2v1h2v4h-2v2h-2v1h-2v-1h-2v-2H8zm13 1h7v2h-7zm0 3h4v2h-4z"/>
<path fill="#fff" d="M6 21h8v2H6zm15 0h3v2h-3zm6 0h3v2h-3z"/>
</svg>最后一台 BB 机</div><span id="status" role="status">正在连接</span></header>
<h1>联系人</h1>
<p id="hint">正在读取设备上的联系人…</p>
<div id="list" role="group" aria-label="选择当前联系人"></div>
<div class="row"><p id="issue" role="status"></p><button type="button" id="retry" hidden>重试</button></div>
<p id="notice" role="status"></p>
<form id="add" autocomplete="off">
<h2>添加联系人</h2>
<label>称呼<input id="name" required maxlength="12" placeholder="最多 6 个字" enterkeyhint="next" spellcheck="false"></label>
<label>手机号码<input id="phone" type="tel" inputmode="tel" required maxlength="24" placeholder="可带国家或地区代码" enterkeyhint="done"></label>
<p id="error" role="alert"></p>
<button id="save" disabled>保存联系人</button>
</form>
<footer><p>仅保存在 BB 机上，添加或切换不会发短信。</p></footer>
<noscript>请用启用了 JavaScript 的浏览器打开此页。</noscript>
</main><script>
'use strict';
const el=id=>document.getElementById(id), form=el('add'), list=el('list'), save=el('save');
let model=null, available=false, busy=false, revision=0, polling=false, signature='';
function feedback(id,text){const e=el(id);if(e.textContent!==text)e.textContent=text}
function controls(){
  const locked=busy||!available;
  save.disabled=locked||!model||model.contacts.length>=8;
  for(const b of list.children)b.disabled=locked;
}
function display(s){
  if(!s||!Array.isArray(s.contacts)||!s.token)throw Error();
  model=s;available=true;
  feedback('status',s.linked?'小屏已连接':'小屏未连接');
  el('status').className=s.linked?'on':'off';
  el('retry').hidden=true;
  feedback('issue',s.linked?'':'已连接设置页，请检查 Mac 转接工具和两根 USB 线。');
  const key=JSON.stringify([s.current,s.contacts]);
  if(key!==signature){
    const focus=document.activeElement.dataset.contact;
    signature=key;
    const count=s.contacts.length;
    feedback('hint',count?'点选联系人，或在 BB 机上连按三下切换。':'还没有联系人。添加第一位后，设备会自动选中。');
    list.textContent='';
    for(const c of s.contacts){
      const b=document.createElement('button'), name=document.createElement('span'),
            tail=document.createElement('small'), action=document.createElement('b');
      const active=c.id===s.current;
      b.type='button';b.className='who';b.dataset.contact=String(c.id);
      b.setAttribute('aria-pressed',String(active));
      name.textContent=c.name;tail.textContent='尾号 '+c.tail;
      name.appendChild(tail);action.textContent=active?'当前':'选择';
      b.append(name,action);b.onclick=()=>{if(!active)send('select',{id:c.id})};
      list.appendChild(b);
    }
    if(focus)for(const b of list.children)if(b.dataset.contact===focus)b.focus({preventScroll:true});
    form.hidden=count>=8;
    if(count>=8)feedback('hint','已存满 8 位联系人。点选一位作为当前联系人。');
    feedback('notice','');
  }
  controls();
}
function disconnected(){
  available=false;controls();
  feedback('status','连接中断');el('status').className='off';
  feedback('issue','请保持连接 BB 机热点，正在重试。');
  feedback('notice','');el('retry').hidden=false;
}
async function request(url,body){
  const controller=new AbortController(), timer=setTimeout(()=>controller.abort(),4500);
  try{
    const res=await fetch('/api/'+url,{method:body?'POST':'GET',cache:'no-store',redirect:'error',signal:controller.signal,body});
    const data=await res.json();
    if(!res.ok)throw {message:data.error||'未能保存，请检查后重试。',device:true};
    return data;
  }finally{clearTimeout(timer)}
}
async function refresh(){
  if(busy||polling||document.hidden)return;
  const stamp=revision;polling=true;
  try{const result=await request('state');if(stamp===revision)display(result)}
  catch(e){if(stamp===revision)disconnected()}
  finally{polling=false}
}
async function send(path,fields){
  if(!available||busy||!model)return;
  busy=true;revision++;controls();
  feedback('error','');feedback('notice',path==='add'?'正在保存…':'正在切换…');
  const draft=[el('name').value,el('phone').value];
  try{
    const state=await request(path,new URLSearchParams({token:model.token,...fields}));
    display(state);
    if(path==='add'&&draft[0]===el('name').value&&draft[1]===el('phone').value)form.reset();
    feedback('notice',path==='select'?'已切换当前联系人。':state.contacts.length===1?'已保存并选中第一位联系人。':'已保存，点选即可切换。');
  }catch(e){
    feedback('notice','');
    if(e.device)feedback(path==='add'?'error':'notice',String(e.message));
    else {disconnected();feedback('issue','未收到设备确认，请重新连接后核对联系人。')}
  }finally{busy=false;controls()}
}
form.onsubmit=e=>{
  e.preventDefault();
  const raw=el('name').value,name=raw.trim(),phone=el('phone').value.trim().replace(/[ -]/g,'');
  if(!name||Array.from(name).length>6||/[\x00-\x1f\x7f-\x9f\u202a-\u202e\u2066-\u2069]/.test(raw)){
    feedback('error','请输入 1 至 6 个字的称呼，不含控制符。');el('name').focus();return;
  }
  if(!/^\+?[0-9]{7,15}$/.test(phone)){
    feedback('error','请输入 7 至 15 位数字，国际号码可在开头加 +。');el('phone').focus();return;
  }
  send('add',{name,phone});
};
el('retry').onclick=refresh;
document.addEventListener('visibilitychange',refresh);
refresh();setInterval(refresh,4000);
</script></body></html>)PAGE";
