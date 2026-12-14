let pattern='', targetKey='';
function updateCodes(){
  const who=model?.contacts.find(c=>c.id===model.current);
  const key=who?who.id+' '+who.tail:'';
  if(key!==targetKey){feedback('bound','');targetKey=key}
  el('codes').hidden=!model;
  feedback('target',who?'当前联系人　'+who.name+' · 尾号 '+who.tail:'请先添加一位联系人。');
  el('bind').disabled=busy||!available||!who;
  el('rule').disabled=busy||!available||!pattern;
  el('words').disabled=busy;
  el('dot').disabled=el('dash').disabled=busy||pattern.length>=5;
  el('undo').disabled=busy||!pattern;
  el('code').value=pattern.replaceAll('.','·').replaceAll('-','—');
}
function edit(next){pattern=next;feedback('saved','');updateCodes()}
el('dot').onclick=()=>edit(pattern+'.');
el('dash').onclick=()=>edit(pattern+'-');
el('undo').onclick=()=>edit(pattern.slice(0,-1));
el('words').oninput=()=>feedback('saved','');
async function configure(path,fields,out){
  if(!available||busy||!model)return;
  busy=true;revision++;controls();
  el(out).className='';feedback(out,'正在等待白板确认…');
  try{
    const result=await request(path,new URLSearchParams({token:model.token,...fields}));
    if(!result.saved)throw Error();
    feedback(out,path==='bind'?'已为尾号 '+fields.tail+' 启用离线短信。未发送消息。':'已保存。短按蓝键进入 CODE，敲出暗号即可预览。');
  }catch(e){
    el(out).className='bad';
    feedback(out,e.device?e.message:'未收到确认，请检查连接并重新扫码。');
  }finally{busy=false;controls()}
}
el('bind').onclick=()=>{
  const who=model.contacts.find(c=>c.id===model.current);
  if(who)configure('bind',{id:String(who.id),tail:who.tail},'bound');
};
el('phrase').onsubmit=e=>{
  e.preventDefault();configure('phrase',{code:pattern,text:el('words').value.trim()},'saved');
};
