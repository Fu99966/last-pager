// All navigation and API requests are intercepted. No socket, serial port or device is needed.
const assert = require('node:assert/strict')
const {execFileSync} = require('node:child_process')
const path = require('node:path')
const {chromium} = require('playwright-core')

const cwd = path.resolve(__dirname, '..')
const origin = 'http://192.168.1.123:8764'
const key = 'Demo123'
const source = execFileSync('.venv/bin/python', ['-B', '-c', 'from pager_lan import page;print(page())'],
                            {cwd, encoding: 'utf8'})
assert.match(source, /<html/i)

async function test(browser, hasKey) {
  const context = await browser.newContext({
    viewport: {width: 390, height: 844}, isMobile: true, hasTouch: true
  })
  const p = await context.newPage()
  p.setDefaultTimeout(6000)
  const errors = [], writes = []
  const state = {token: 'mock-csrf', current: 1, linked: true,
                 contacts: [{id: 1, name: '测试甲', tail: '0001'}]}
  let loaded = 0, rejectAdd = true, offline = false
  p.on('pageerror', e => errors.push(e.message))
  await context.route('**/*', async route => {
    const q = route.request(), url = new URL(q.url())
    try {
      assert.equal(url.origin, origin)
      assert.equal(url.search, '')
      if (url.pathname === '/favicon.ico') return route.abort()
      if (url.pathname === '/' && q.method() === 'GET')
        return route.fulfill({contentType: 'text/html;charset=utf-8', body: source})
      const header = q.headers()['x-pager-key']
      if (!hasKey) {
        assert.ok(!header)
        assert.equal(q.method(), 'GET')
        return route.fulfill({status: 403, json: {error: '请重新扫码'}})
      }
      assert.equal(header, key)
      if (url.pathname === '/api/state') {
        assert.equal(q.method(), 'GET')
        if (offline) return route.abort()
        loaded++
      } else {
        assert.equal(q.method(), 'POST')
        const form = new URLSearchParams(q.postData())
        assert.equal(form.get('token'), state.token)
        writes.push(url.pathname)
        if(url.pathname==='/api/bind'){
          assert.equal(form.get('id'),'2'); assert.equal(form.get('tail'),'0002')
          return route.fulfill({json:{saved:true}})
        }
        if(url.pathname==='/api/phrase'){
          assert.equal(form.get('code'),'.-'); assert.equal(form.get('text'),'回家啦')
          return route.fulfill({json:{saved:true}})
        }
        if (url.pathname === '/api/add') {
          assert.equal(form.get('name'), '测试乙')
          assert.equal(form.get('phone'), '0000002')
          if (rejectAdd) return route.fulfill({status: 409, json: {error: '设备暂未确认'}})
          state.contacts.push({id: 2, name: form.get('name'), tail: '0002'})
        } else {
          assert.equal(url.pathname, '/api/select')
          assert.equal(form.get('id'), '2')
          state.current = 2
        }
      }
      return route.fulfill({json: state})
    } catch (e) {
      errors.push(e.message)
      return route.abort()
    }
  })
  try {
    await p.goto(origin + (hasKey ? '/#' + key : '/'))
    if (!hasKey) {
      await p.waitForFunction(() => /扫码|二维码|配对|失效|中断|过期|连接失败|重试/.test(document.body.innerText))
      assert.equal(await p.locator('.who').count(), 0)
      assert.ok(!await p.locator('#save').isVisible() || await p.isDisabled('#save'))
      assert.equal(loaded, 0)
      assert.deepEqual(writes, [])
      return
    }
    await p.waitForSelector('#status.on')
    assert.ok(loaded > 0)
    const selected = '.who[aria-pressed="true"]'
    assert.match(await p.innerText(selected), /测试甲/)
    await p.fill('#name', '测试乙')
    await p.fill('#phone', '0000002')
    await p.click('#save')
    await p.getByText('设备暂未确认', {exact: true}).waitFor()
    assert.equal(await p.inputValue('#phone'), '0000002')
    assert.equal(await p.locator('.who').count(), 1)
    rejectAdd = false
    await p.click('#save')
    await p.waitForSelector('.who:nth-child(2)')
    assert.match(await p.innerText(selected), /测试甲/)
    assert.equal(await p.inputValue('#phone'), '')
    await p.click('.who:nth-child(2)')
    await p.waitForSelector(selected + ':nth-child(2)')
    assert.equal(await p.locator(selected).count(), 1)
    assert.match(await p.innerText(selected), /测试乙/)
    assert.deepEqual(writes, ['/api/add', '/api/add', '/api/select'])
    await p.setViewportSize({width: 320, height: 610})
    assert.ok(await p.evaluate(() => document.documentElement.scrollWidth <= 320))
    await p.click('#bind')
    await p.waitForFunction(()=>document.querySelector('#bound').textContent.includes('0002'))
    await p.click('#dot');await p.click('#dash')
    await p.fill('#words','回家啦');await p.click('#rule')
    await p.waitForFunction(()=>document.querySelector('#saved').textContent.includes('已保存'))
    assert.deepEqual(writes.slice(3),['/api/bind','/api/phrase'])
    assert.ok(await p.evaluate(()=>document.documentElement.scrollWidth<=320))
    await p.screenshot({path:'.work/morse-mobile.png',fullPage:true})
    offline = true
    await p.waitForSelector('#retry')
    assert.ok(await p.isDisabled('#save'))
    assert.ok((await p.innerText('#issue')).trim())
    offline = false
    await p.click('#retry')
    await p.waitForSelector('#status.on')
    assert.match(await p.innerText(selected), /测试乙/)
  } finally {
    await context.close()
    assert.deepEqual(errors, [])
  }
}

;(async () => {
  const browser = await chromium.launch({channel: 'chrome', headless: true,
    args: ['--disable-background-networking', '--host-resolver-rules=MAP * ~NOTFOUND']})
  try {
    await test(browser, true)
    await test(browser, false)
    console.log('PASS simulated LAN phone: key, loading, add, rejection, selection, retry, no-key access')
  } finally {await browser.close()}
})().catch(e => {console.error(e); process.exitCode = 1})
