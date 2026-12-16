const { test } = require('node:test')
const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const vm = require('node:vm')
const ts = require('typescript')
const source = fs.readFileSync(path.join(__dirname, '../src/data/clock.ts'), 'utf8')
const context = { exports: {} }
vm.runInNewContext(ts.transpileModule(source, { compilerOptions: {
  module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022,
} }).outputText, context)
const { civilTime, offsetText, regions, zoneEdit } = context.exports

test('device date and time share one offset, independent of the browser', () => {
  const stamp = Date.parse('2026-12-16T02:49:49Z') / 1000
  assert.deepEqual({ ...civilTime(stamp, -300) }, { date: '2026-12-15', time: '21:49' })
  assert.equal(civilTime(stamp, 345).time, '08:34')
  assert.equal(civilTime(stamp, 0).time, '02:49')
  assert.equal(civilTime(stamp, null).time, '--:--')
  assert.equal(civilTime(0, -300).date, '—')
  assert.equal(civilTime(null, 0).time, '--:--')
  assert.equal(offsetText(0), 'UTC+00:00')
  assert.equal(offsetText(-210), 'UTC−03:30')
  assert.equal(offsetText(345), 'UTC+05:45')
  assert.equal(offsetText(null), '—')
})

test('fixed offset, automatic detection and named zone payloads do not overlap', () => {
  const args = [' Asia/Kathmandu ', 345]
  assert.deepEqual({ ...zoneEdit(6, 'auto', ...args) }, { revision: 6, mode: 'auto' })
  assert.deepEqual({ ...zoneEdit(6, 'region', ...args) }, { revision: 6, mode: 'region', zone: 'Asia/Kathmandu' })
  assert.deepEqual({ ...zoneEdit(6, 'fixed', ...args) }, { revision: 6, mode: 'fixed', offset: 345 })
  const choices = regions('Asia/Kathmandu', 'Asia/Kathmandu', null, 'UTC')
  assert.ok(choices.includes('Asia/Kathmandu') && choices.includes('UTC'))
  assert.equal(choices.length, new Set(choices).size)
})
