const fs=require('node:fs'), assert=require('node:assert/strict'), {chromium}=require('playwright-core')
fs.mkdirSync('.work/phonecheck',{recursive:true})
;(async()=>{
 const source=fs.readFileSync('firmware/pager_link/ui.h','utf8').split('R"PAGE(')[1].split(')PAGE"')[0]
 const b=await chromium.launch({channel:'chrome',headless:true})
 try{
 const p=await b.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true})
 const errors=[];p.on('pageerror',e=>errors.push(e.message))
 let down=false, bad=false, posts=0
 let state={token:'cs-rf-T',current:0,contacts:[],linked:true}
 await p.route('**/*',async r=>{
 const q=r.request(),u=new URL(q.url())
 if(u.origin!=='http://example.invalid')throw Error('external call')
 if(u.pathname==='/')return r.fulfill({contentType:'text/html;charset=utf-8',body:source})
 if(down)return r.abort()
 if(q.method()==='POST'){
 posts++;const form=new URLSearchParams(q.postData());assert.equal(form.get('token'),state.token)
 if(bad)return r.fulfill({status:409,json:{error:'<b>重复</b>'}})
 if(u.pathname==='/api/add'){
 const id=state.contacts.length+1;const phone=form.get('phone')
 assert.equal(phone,id===1?'+1234567890':'+1234567891')
 state.contacts.push({id,name:form.get('name'),tail:phone.slice(-4)});if(!state.current)state.current=id
 }else if(u.pathname==='/api/select')state.current=Number(form.get('id'));else throw Error('wrong endpoint')
 }else if(u.pathname!=='/api/state')return r.abort()
 return r.fulfill({json:state})
 })
 await p.goto('http://example.invalid/')
 p.setDefaultTimeout(5500)
 await p.waitForSelector('#status.on')
 await p.screenshot({path:'.work/phonecheck/empty.png'})
 await p.fill('#name','七个字符不正确');await p.fill('#phone','+1234567890');await p.click('#save');assert.equal(posts,0)
 await p.fill('#name','张三');await p.fill('#phone','123');await p.click('#save');assert.equal(posts,0)
 await p.fill('#phone','+1234567890');await p.click('#save');await p.waitForSelector('.who')
 await p.fill('#name','长辈六个字啊')
 await p.fill('#phone','+1234567890')
 bad=true;await p.click('#save');await p.getByText('<b>重复</b>',{exact:true}).waitFor();assert.equal(await p.locator('#error b').count(),0)
 bad=false;await p.fill('#phone','+1234567891');await p.click('#save');await p.waitForSelector('.who:nth-child(2)');assert.equal(state.current,1)
 await p.click('.who:nth-child(2)');await p.waitForSelector('.who[aria-pressed="true"]:nth-child(2)')
 await p.screenshot({path:'.work/phonecheck/full.png'})
 await p.fill('#name','草稿');state.current=1
 await p.waitForSelector('.who[aria-pressed="true"]:nth-child(1)');assert.equal(await p.inputValue('#name'),'草稿')
 down=true;await p.waitForSelector('#retry');assert.ok(await p.isDisabled('#save'));assert.equal(await p.inputValue('#name'),'草稿')
 down=false;state.linked=false;state.contacts.push({id:3,name:'<img src=x onerror=alert(1)>',tail:'1234'})
 await p.click('#retry');await p.waitForSelector('.who:nth-child(3)');assert.equal(await p.locator('img').count(),0)
 await p.setViewportSize({width:320,height:610});assert.ok(await p.evaluate(()=>document.body.scrollWidth<=320))
 assert.deepEqual(errors,[])
 console.log('PASS with',posts,'test POSTs')
 }finally{await b.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
