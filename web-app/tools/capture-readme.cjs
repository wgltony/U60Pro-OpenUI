// Capture the built dashboard using synthetic fixtures only. No server or router.
// npm run build; npm install --no-save --package-lock=false playwright-core@1.56.1
// node tools/capture-readme.cjs (from web-app; Chrome must be installed)
// PLAYWRIGHT_MODULE may point to an isolated playwright-core installation.
const fs = require('node:fs')
const path = require('node:path')
const assert = require('node:assert/strict')
const { execFileSync } = require('node:child_process')
const { chromium } = require(process.env.PLAYWRIGHT_MODULE || 'playwright-core')
const root = path.resolve(__dirname, '../..')
const base = path.join(root, 'web-app/dist')
const origin = 'http://u60-demo.test:8080'
const fixtures = JSON.parse(execFileSync('python3', ['-c', `import runpy,json,random,time
random.seed(130)
time.time=lambda:1797381660
m=runpy.run_path('web-app/tools/mock_agent.py')
d={k:fn() for k,fn in m['ROUTES_GET'].items()}
d['/api/sms/list']=m['sms_list']()
d['/api/dashboard']['sms_unread']=2
print(json.dumps(d))`], { cwd: root }))

async function capture() {
  const browser = await chromium.launch({ channel: 'chrome', headless: true })
  try {
    for (const lang of ['zh', 'en']) {
      const out = path.join(root, 'docs/images/readme', lang)
      fs.mkdirSync(out, { recursive: true })
      const page = await browser.newPage({ viewport: { width: 1280, height: 900 }, serviceWorkers: 'block', reducedMotion: 'reduce', timezoneId: 'Australia/Sydney' })
      page.setDefaultTimeout(8000)
      const errors = [], unexpected = []
      page.on('pageerror', e => errors.push(e.message))
      await page.addInitScript(l => {
        sessionStorage.setItem('zte_token', 'synthetic-demo-session')
        localStorage.setItem('u60.lang', l)
        localStorage.setItem('u60.theme', 'light')
      }, lang)
      await page.route('**/*', async route => {
        const req = route.request(), u = new URL(req.url())
        if (u.hostname !== 'u60-demo.test') { unexpected.push(u.origin); return route.abort() }
        if (u.port === '9090') {
          const headers = { 'access-control-allow-origin': origin, 'access-control-allow-headers': 'authorization, content-type', 'access-control-allow-methods': 'GET, POST, PUT, DELETE, OPTIONS' }
          if (req.method() === 'OPTIONS') return route.fulfill({ status: 204, headers })
          const permitted = req.method() === 'GET' || ['/api/screen/language', '/api/sms/list'].includes(u.pathname)
          assert(permitted, `Unexpected demo mutation: ${req.method()} ${u.pathname}`)
          return route.fulfill({ headers, json: { ok: true, data: fixtures[u.pathname] || {} } })
        }
        const local = path.resolve(base, '.' + (u.pathname === '/' ? '/index.html' : u.pathname))
        if (!local.startsWith(base + path.sep)) return route.abort()
        return route.fulfill({ path: local })
      })
      await page.goto(origin)
      await page.locator('.orbit-hero').waitFor()
      await page.evaluate(() => document.fonts.ready)
      const snap = async name => {
        await page.evaluate(() => window.scrollTo(0, 0))
        await page.screenshot({ path: path.join(out, `web-${name}.png`), animations: 'disabled' })
      }
      const nav = async name => {
        await page.locator('aside').getByRole('button', { name, exact: false }).first().click()
      }
      await snap('home')
      await nav(lang === 'zh' ? '监控' : 'Monitor')
      await page.getByText(lang === 'zh' ? '热点用量排行' : 'Wi-Fi usage ranking', { exact: true }).waitFor()
      await snap('monitor')
      await page.getByRole('tab', { name: lang === 'zh' ? '定时任务' : 'Schedules', exact: true }).click()
      await page.getByText(lang === 'zh' ? '定时任务时区' : 'Schedule time zone', { exact: true }).waitFor()
      await snap('schedules')
      await nav(lang === 'zh' ? '短信' : 'SMS')
      await page.getByRole('button', { name: lang === 'zh' ? '新建' : 'New', exact: true }).waitFor()
      await snap('sms')
      await nav('DevUI')
      await page.getByText(lang === 'zh' ? '设备时间与时区' : 'Device time & zone', { exact: true }).waitFor()
      await snap('devui')
      await nav(lang === 'zh' ? '网络' : 'Network')
      await page.getByRole('tab', { name: 'Wi-Fi', exact: true }).click()
      await page.getByTitle(lang === 'zh' ? '显示入网二维码' : 'Show join QR code').first().click()
      await page.locator('svg').filter({ has: page.locator('title') }).first().waitFor()
      await page.setViewportSize({ width: 1280, height: 1080 })
      await snap('wifi-qr')
      await page.setViewportSize({ width: 1280, height: 900 })
      await nav(lang === 'zh' ? '信号' : 'Signal')
      await page.getByText('RSRP', { exact: true }).first().waitFor()
      await snap('signal')
      await nav(lang === 'zh' ? '首页' : 'Home')
      await page.setViewportSize({ width: 390, height: 844 })
      await page.locator('.orbit-hero').waitFor()
      await snap('mobile')
      assert.deepEqual(errors, [])
      assert.deepEqual(unexpected, [])
      console.log(`Captured ${lang}: home / monitor / schedules / SMS / clock / Wi-Fi QR / signal / mobile; zero external requests`)
      await page.close()
    }
  } finally { await browser.close() }
}
capture().catch(e => { console.error(e); process.exitCode = 1 })
