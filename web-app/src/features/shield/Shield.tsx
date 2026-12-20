import { useState } from 'react'
import { get, post, put, upload } from '../../data/client'
import { usePoll } from '../../data/poll'
import { locale, t } from '../../i18n'
import { ICheck, IShield, IX } from '../../icons'
import { Card, PageHeader, Skeleton } from '../../ui/primitives'
import { Button, Input, Toggle } from '../../ui/controls'
import { confirm, toast, toastError } from '../../ui/feedback'
import { maxBytes, payload, source, tiers, type Tier } from './feeds'
import './shield.css'

type Config = { enabled: boolean; enhanced: boolean; revision: number; allow: string[]; block: string[] }
type Data = {
  state: 'off' | 'active' | 'paused' | 'error' | 'starting'; config: Config; pause_seconds: number
  paths: { queries: number; blocked: number }[]; recent: { rule: string; path: number; count: number }[]
  basic: number; entries: number; tier: Tier | null; version: string
}
type Result = { domain: string; kind: 'basic' | 'custom' | 'light' | 'allow' | 'pass' | 'local'; rule: string; revision: number; version: string }
const endpoint = '/api/shield'
const advice = () => ({
  Light: t('Minimal risk. Blocks common ads and trackers.'),
  Normal: t('Low risk. Adds phishing, scam and malware domains.'),
  Pro: t('Recommended. Balanced filtering, including app crash trackers.'),
  'Pro++': t('Moderate risk. Some referral links and sites may stop working.'),
  Ultimate: t('High risk. May break app features, location lookup and sign-in.'),
})
const load = async () => await get(endpoint) as unknown as Data
const num = (n: number) => n.toLocaleString(locale())
const hint = 'text-xs leading-5 text-ink2'
const isBlocked = (r: Result) => ['basic', 'light', 'custom'].includes(r.kind)

function Emblem({ active }: { active: boolean }) {
  return <svg viewBox="0 0 112 112" className="dns-emblem" fill="none" stroke="currentColor" aria-hidden="true">
    <circle cx="56" cy="56" r="52" opacity=".28" strokeDasharray="1 4" strokeWidth="3" />
    <circle cx="56" cy="56" r="44" opacity=".34" />
    <circle cx="56" cy="56" r="44" strokeWidth="2" strokeDasharray="38 31.115" strokeDashoffset="5" />
    <path d="M56 24 82 35v18q0 20-26 35Q30 73 30 53V35Z" strokeWidth="2.5" fill="currentColor" fillOpacity=".12" />
    <path d={active ? 'M44 55l9 9 16-19' : 'M46 55h20'} strokeWidth="4" strokeLinecap="round" strokeLinejoin="round" />
  </svg>
}

export default function Shield() {
  const { data, error, mutate, refresh } = usePoll('shield', load, 4000)
  const [busy, setBusy] = useState(false)
  const [progress, setProgress] = useState('')
  const [input, setInput] = useState('')
  const [result, setResult] = useState<Result & { tier: Tier | null }>()
  const [choice, setChoice] = useState<Tier>()
  if (!data) return error ? <Button onClick={refresh}>{t('Retry')}</Button> : <Skeleton className="h-64" />
  const { config, paths, state, recent, pause_seconds: left, version, tier, entries } = data
  const selected = choice ?? tier ?? 'Pro'
  const labels = [t('Direct / relay'), 'Clash', 'WireGuard']
  const kinds = { basic: t('Built-in rules'), light: t('HaGeZi {tier}', { tier: tier ?? '' }), custom: t('Block list'), allow: t('Allow list'), pass: t('No matching rule'), local: t('Local address') }
  const states = { active: t('Filtering DNS'), off: t('Protection off'), starting: t('Starting protection'), paused: t('Paused for {m} min', { m: Math.ceil(left / 60) }), error: t('Filter unavailable') }
  const checked = result?.revision === config.revision && result.version === version && result.tier === tier ? result : null
  const queries = paths.reduce((s, p) => s + p.queries, 0)
  const blocked = paths.reduce((s, p) => s + p.blocked, 0)
  const active = !error && state === 'active'
  const disabled = busy || !!error
  async function run(task: () => Promise<unknown>) {
    if (busy) return
    setBusy(true)
    try {
      const next = await task()
      if (next) mutate(next as Data)
    } catch (e) { toastError(e); refresh() } finally { setProgress(''); setBusy(false) }
  }
  const save = (patch: Partial<Config>) => run(() => put(endpoint, { ...config, ...patch }))
  const action = (op: string, minutes?: number) => run(() => post('/api/shield/action', { op, minutes }))
  async function install(file?: File) {
    await run(async () => {
      let blob: Blob
      if (file) blob = file
      else {
        setProgress(t('Downloading…'))
        const abort = new AbortController()
        const timeout = setTimeout(() => abort.abort(), 30000)
        try {
          const res = await fetch(source(selected), { credentials: 'omit', referrerPolicy: 'no-referrer', cache: 'no-store', signal: abort.signal })
          if (!res.ok) throw new Error()
          blob = await res.blob()
        } catch { throw new Error(t('Download failed. Import the selected list instead.')) } finally { clearTimeout(timeout) }
      }
      if (blob.size > maxBytes) throw new Error(t('Maximum file size: 10 MiB'))
      setProgress(t('Uploading…'))
      const body = payload(blob, selected, tier, version, config.revision)
      let next = await upload('/api/shield/feed', body, (n, total) => setProgress(n === total ? t('Checking rules…') : `${Math.round(n / total * 100)}%`), 60000)
      setChoice(undefined)
      setResult(undefined)
      // Applying a tier opts into the list, never into global DNS filtering.
      if (!config.enhanced) next = await put(endpoint, { ...config, enhanced: true })
      toast(t('{tier} applied', { tier: selected }))
      return next
    })
  }
  function check() {
    void run(async () => {
      const res = await post('/api/shield/action', { op: 'check', domain: input.trim() })
      setResult({ ...res as Result, revision: config.revision, version, tier })
    })
  }
  async function add(key: 'allow' | 'block', domain: string) {
    const other = key === 'allow' ? 'block' : 'allow'
    if (!await confirm({ title: key === 'allow' ? t('Allow domain and subdomains?') : t('Block domain and subdomains?'), body: domain, confirmLabel: kinds[key === 'allow' ? 'allow' : 'custom'] })) return
    await save({ [key]: [...config[key], domain], [other]: config[other].filter(d => d !== domain) })
  }
  return <div className="space-y-4">
    <PageHeader title={t('DNS shield')} sub={t('Filter hotspot ads before direct or proxy forwarding.')} actions={<div className="flex items-center gap-3 text-sm font-medium">{t('Ad blocking')}<Toggle label={t('Ad blocking')} checked={config.enabled} disabled={disabled} onChange={enabled => save({ enabled })} /></div>} />
    <section className="dns-hero" data-state={error ? 'error' : state}>
      <div className="flex items-center gap-4">
        <Emblem active={active} />
        <div><p className="dns-tag">OPENUI · DNS</p><h2 className="mt-1 text-xl font-bold" aria-live="polite">{error ? t('Status unavailable') : states[state]}</h2>
          <p className="mt-1 text-xs text-slate-300">{config.enhanced ? `+ ${kinds.light}` : kinds.basic} · {t('On device')}</p>
        </div>
      </div>
      <div className="dns-stats tnum">
        <div>{t('Blocked queries')}<strong>{num(blocked)}</strong></div>
        <div>{t('Inspected')}<strong>{num(queries)}</strong></div>
        <div>{t('Block rate')}<strong>{queries ? `${(100 * blocked / queries).toFixed(1)}%` : '—'}</strong></div>
      </div>
      <div className="dns-actions">
        {error ? <button onClick={refresh}>{t('Retry')}</button> : state === 'error' ? <button disabled={busy} onClick={() => action('retry')}>{t('Retry')}</button> : state === 'paused' ? <button disabled={busy} onClick={() => action('resume')}>{t('Resume protection')}</button> : active ? <>{t('Pause filtering')}{[5, 15, 60].map(n => <button key={n} disabled={busy} onClick={() => action('pause', n)}>{t('{n} min', { n })}</button>)}</> : <span>{t('Does not change DNS servers or proxy subscriptions.')}</span>}
      </div>
    </section>
    <div className="grid gap-4 lg:grid-cols-2">
      <div className="min-w-0 space-y-4">
        <Card title={t('Traffic paths')} action={<span className="text-xs text-ink2">{t('Blocked / inspected')}</span>}>
          {paths.map(({ queries: q, blocked: b }, i) => <div key={i} className="mb-3 mt-1">
            <div className="mb-1.5 flex items-center justify-between text-[13px]"><span className="flex items-center gap-2 font-semibold"><span className={`dns-dot dns-path-${i}`} />{labels[i]}</span><span className="tnum text-ink2">{q ? <><b className="text-ink">{num(b)}</b> / {num(q)}</> : t('No queries')}</span></div>
            <div className="h-1.5 overflow-hidden rounded-full bg-line/10"><div className={`h-full rounded-full dns-path-${i}`} style={{ width: `${q ? b / q * 100 : 0}%` }} /></div>
          </div>)}
          <p className={hint}>{t('Session counters include retries. Paths use router marks, not the final exit node.')}</p>
        </Card>
        <Card title={t('Recent matches')} action={<Button variant="ghost" size="sm" disabled={disabled || !queries} onClick={async () => { if (await confirm({ title: t('Clear counters and matches?'), body: t('This keeps your rules.'), confirmLabel: t('Clear') })) await action('clear') }}>{t('Clear')}</Button>}>
          <p className={hint}>{t('Only 16 matched rule suffixes in memory. No client IDs or browsing history.')}</p>
          {!recent.length && <div className="mt-3 flex items-center justify-center gap-2 rounded-xl bg-surface2 py-6 text-sm text-ink2"><IShield />{t('No matches yet')}</div>}
          {recent.map(({ rule, path, count }) => <div key={`${path}:${rule}`} className="mt-2 flex items-center justify-between gap-3 border-t border-line/10 pt-2">
            <div className="min-w-0"><p className="break-all text-sm font-semibold">{rule}</p><div className="flex items-center gap-1.5 text-xs text-ink2"><span className={`dns-dot dns-path-${path}`} />{labels[path]} · ×{num(count)}</div></div>
            <Button className="shrink-0" size="sm" disabled={disabled || config.allow.includes(rule)} onClick={() => add('allow', rule)}>{config.allow.includes(rule) ? <ICheck /> : t('Allow domain')}</Button>
          </div>)}
        </Card>
      </div>
      <div className="order-first min-w-0 space-y-4 lg:order-last">
        <Card title={t('Rule library')} action={<span className={hint}>{kinds.basic} · {num(data.basic)}</span>}>
          <div className="flex items-center justify-between gap-2 text-sm font-semibold">
            <a className="hover:underline" href="https://github.com/hagezi/dns-blocklists#blocking-intensity" target="_blank" rel="noreferrer">{t('HaGeZi Multi')} ↗</a>
            <Toggle label={t('Use installed tier')} checked={config.enhanced} disabled={disabled || !tier} onChange={enhanced => save({ enhanced })} />
          </div>
          <p className="mt-1 text-xs font-medium text-ink2" aria-live="polite">{tier ? <><b className="text-ink">{t('Installed: {tier}', { tier })}</b> · {num(entries)} · v{version}</> : t('No tier installed')}</p>
          <fieldset className="dns-tiers" disabled={disabled}>
            <legend className="sr-only">{t('Blocking level')}</legend>
            {tiers.map((name, i) => <label key={name}>
              <input type="radio" name="tier" value={name} checked={name === selected} onChange={() => setChoice(name)} className="sr-only" />
              <span><i aria-hidden="true">{tiers.map((key, j) => <b key={key} data-lit={j <= i} />)}</i>{name}</span>
            </label>)}
          </fieldset>
          <p role="status" className={`text-[13px] leading-5 ${selected === 'Ultimate' || selected === 'Pro++' ? 'text-warn' : 'text-ink'}`}>{advice()[selected]}</p>
          <div className="my-3 flex flex-wrap items-center gap-2"><Button variant="primary" disabled={disabled} loading={!!progress} onClick={() => install()}>{progress || (tier === selected && config.enhanced ? t('Update {tier}', { tier: selected }) : t('Apply {tier}', { tier: selected }))}</Button>
            <label className="relative overflow-hidden rounded-lg bg-surface2 px-3 py-2 text-[13px] font-semibold focus-within:ring-2">{t('Import file')}<input type="file" accept=".txt" disabled={disabled} className="absolute inset-0 cursor-pointer opacity-0" onChange={e => { const f = e.target.files?.[0]; e.target.value = ''; if (f) void install(f) }} /></label>
          </div>
          <p className={hint}>{t('Apply downloads one tier from GitHub. Import the matching Wildcard Domains file to use it offline. Both replace the previous tier and keep exceptions.')}</p>
          {!config.enabled && <p className="mt-1 text-xs text-warn">{t('Turn on ad blocking at the top to start filtering.')}</p>}
        </Card>
        <Card title={t('Test a domain')}>
          <p className={hint}>{t('Local rule preview only. No DNS request. Allow rules take priority and include subdomains.')}</p>
          <form className="my-3 flex gap-2" onSubmit={e => { e.preventDefault(); check() }}><Input aria-label={t('Test a domain')} autoCapitalize="none" autoComplete="off" spellCheck={false} placeholder={t('ads.example.org')} value={input} onChange={e => { setResult(undefined); setInput(e.target.value) }} /><Button className="shrink-0" variant="primary" disabled={disabled || !input.trim()}>{t('Check rules')}</Button></form>
          {checked && <div className="mb-3 rounded-xl bg-surface2 p-3 text-[13px]" role="status">
            <strong className={isBlocked(checked) ? 'text-warn' : 'text-accent'}>{isBlocked(checked) ? t('Would block') : t('Would allow')}</strong> · {kinds[checked.kind]}
            <p className="my-1 break-all text-ink2">{checked.rule || checked.domain}</p>
            {checked.kind !== 'local' && <Button size="sm" variant="outline" disabled={disabled || checked.kind === 'allow'} onClick={() => add(isBlocked(checked) ? 'allow' : 'block', checked.domain)}>{isBlocked(checked) ? t('Allow domain') : checked.kind === 'allow' ? t('Remove allow rule first') : t('Block domain')}</Button>}
          </div>}
          {(['allow', 'block'] as const).map(k => <details key={k} className="border-t border-line/10 text-[13px]"><summary className="cursor-pointer py-2 font-semibold">{k === 'allow' ? kinds.allow : kinds.custom} · {config[k].length}</summary>
            <div className="max-h-64 overflow-y-auto">{config[k].map(domain => <div key={domain} className="flex items-center justify-between gap-2"><span className="break-all">{domain}</span><Button variant="ghost" className="shrink-0" aria-label={t('Remove {domain}', { domain })} onClick={() => save({ [k]: config[k].filter(d => d !== domain) })} disabled={disabled}><IX size={16} /></Button></div>)}</div>
          </details>)}
        </Card>
      </div>
    </div>
    <p className={hint}>{t('Covers visible DNS on port 53, including Clash TUN and WireGuard routes. Private DNS, app VPNs, cached addresses and ads served by the content domain can bypass filtering.')}</p>
  </div>
}
