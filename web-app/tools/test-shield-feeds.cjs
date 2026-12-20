const { test } = require('node:test')
const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const vm = require('node:vm')
const ts = require('typescript')

const context = { exports: {}, Blob }
const feeds = fs.readFileSync(path.join(__dirname, '../src/features/shield/feeds.ts'), 'utf8')
vm.runInNewContext(ts.transpileModule(feeds, {
  compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
}).outputText, context)
const { tiers, source, payload, maxBytes } = context.exports

test('all five tiers point to complete HaGeZi wildcard domain files', () => {
  assert.deepEqual([...tiers], ['Light', 'Normal', 'Pro', 'Pro++', 'Ultimate'])
  const stems = ['light', 'multi', 'pro', 'pro.plus', 'ultimate']
  tiers.forEach((tier, i) => assert.equal(source(tier), `https://raw.githubusercontent.com/hagezi/dns-blocklists/main/wildcard/${stems[i]}-onlydomains.txt`))
  assert.equal(maxBytes, 10 * 1024 * 1024)
})

test('feed carries the expected old state and preserves file bytes including CRLF', async () => {
  const file = new Blob(['# Title: test\r\nexample.org\r\n'])
  for (const previous of [null, 'Normal']) {
    const body = Buffer.from(await payload(file, 'Pro++', previous, '2026.12', 3).arrayBuffer())
    const pos = body.indexOf(10)
    assert.ok(pos > 0 && pos < 512)
    assert.deepEqual(JSON.parse(body.subarray(0, pos)), { tier: 'Pro++', previous, version: '2026.12', revision: 3 })
    assert.deepEqual(body.subarray(pos + 1), Buffer.from(await file.arrayBuffer()))
  }
})
