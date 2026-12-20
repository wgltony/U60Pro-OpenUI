const { test } = require('node:test')
const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const vm = require('node:vm')
const ts = require('typescript')

const context = { exports: {} }
const source = fs.readFileSync(path.join(__dirname, '../src/features/network/wifiCode.ts'), 'utf8')
vm.runInNewContext(ts.transpileModule(source, {
  compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
}).outputText, context)
const { joinCode, parseWifiCode } = context.exports
const band = { enabled: true, active: true, ssid: 'U60;中,:', password: 'ab\\c"de;f', security: 'sae-mixed', hidden: true }

test('relay import round-trips the same escaped WPA payload as the panel', () => {
  const code = joinCode(band)
  assert.equal(code, String.raw`WIFI:T:WPA;S:U60\;中\,\:;P:ab\\c\"de\;f;H:true;;`)
  assert.deepEqual({ ...parseWifiCode(code) }, {
    ssid: band.ssid, security: 'wpa2_wpa3', password: band.password, hidden: true,
  })
  assert.equal(parseWifiCode(joinCode({ ...band, security: 'sae' })).security, 'wpa3')
})

test('inactive, unsupported and masked networks cannot generate a join code', () => {
  for (const patch of [{ enabled: false }, { active: false }, { password: '••••••••' }, { ssid: '' }, { security: 'unknown' }]) {
    assert.equal(joinCode({ ...band, ...patch }), null)
  }
  const open = joinCode({ ...band, security: 'none' })
  assert.equal(open.includes('P:'), false)
  assert.equal(parseWifiCode(open).security, 'open')
})

test('relay import rejects ambiguous credentials, unrelated links and unsupported formats', () => {
  for (const value of ['https://example.org/', 'WIFI:T:WPA;S:x;;', 'WIFI:T:nopass;S:x;P:secret;;',
    'WIFI:T:nopass;S:first;S:second;;', 'WIFI:T:nopass;S:x;H:maybe;;', 'WIFI:T:WEP;S:x;P:password;;',
    'WIFI:T:nopass;S:x\\;', 'WIFI:T:nopass;S:abc' + 'x'.repeat(1024) + ';;']) {
    assert.equal(parseWifiCode(value), null)
  }
})
