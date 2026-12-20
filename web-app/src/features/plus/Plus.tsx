import { useState } from 'react'
import { get, post, put } from '../../data/client'
import { api } from '../../data/api'
import { usePoll } from '../../data/poll'
import { browserZone, civilTime, offsetText, regions } from '../../data/clock'
import { t } from '../../i18n'
import { formatBytes, formatSpeed } from '../../format'
import { Card, PageHeader, Skeleton } from '../../ui/primitives'
import { Button, Field, Input, Select, Toggle } from '../../ui/controls'
import { confirm, toast, toastError } from '../../ui/feedback'
import { Tabs } from '../../ui/Tabs'
import AutomationTab from './AutomationTab'

const url = '/api/monitor'
const names = () => ({ wifi: 'Wi-Fi', mobile: t('Mobile data'), nfc: 'NFC', power: t('USB output'), scan: t('Scan neighbors'), speed: t('Download test'), reconnect: t('Reconnect cellular') })
type Target = keyof ReturnType<typeof names>
type Timer = { off: number; on: number }
type Config = { revision: number; wifi: Timer | null; mobile: Timer | null; offset: number; zone?: string; caps: Record<string, number> }
type Station = { band: string; down: number; up: number; online: boolean; kbps: [number, number] | null }
type Sample = [number, number | null, number | null, string?, string?, string?]
type Data = { config: Config; now: number; device_zone?: string | null; schedule_minute?: number | null; clients: Record<string, Station>; signal: Sample[]; days: Record<string, number>; hardware: Partial<Record<Target, boolean | null>> & { connected?: string }; caps_ok: boolean | null; events: [number, Target, boolean, boolean, number?][]; neighbors: Record<string, unknown>; stale: boolean }
const read = async () => await get(url) as unknown as Data
const clock = (ts: number) => new Date(ts * 1000).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', hour12: false })
const minute = (value: string) => Number(value.slice(0, 2)) * 60 + Number(value.slice(3))
const hhmm = (m: number) => `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`
type Save = (config: Config) => Promise<void>
function Schedules({ data, save, busy }: { data: Data; save: Save; busy: boolean }) {
  const cfg = data.config
  const [wifi, setWifi] = useState(cfg.wifi)
  const [mobile, setMobile] = useState(cfg.mobile)
  const [zone, setZone] = useState(() => cfg.zone ?? (cfg.wifi || cfg.mobile ? '' : data.device_zone || browserZone()))
  const [options] = useState(() => regions(data.device_zone, cfg.zone))
  const valid = [wifi, mobile].every(t => !t || ((t.on - t.off + 1440) % 1440 >= 5 && (t.off - t.on + 1440) % 1440 >= 5))
  return <Card title={t('Daily schedules')}>
    <div className="space-y-4 text-sm">
      <p className="text-xs leading-5 text-ink2">{t('Schedules stay in the saved zone when you travel. Missing minutes are skipped; repeated minutes run once. Turning off Wi-Fi may disconnect you and the relay. Keep panel or USB access.')}</p>
      <Field label={t('Schedule time zone')}>
        <Select value={zone} disabled={busy} onChange={e => setZone(e.target.value)}>
          <option value="">{t('Keep saved offset')} · {offsetText(cfg.offset)}</option>
          {options.map(z => <option key={z} value={z}>{z}</option>)}
        </Select>
      </Field>
      {!data.now ? <p className="text-xs text-warn">{t('Waiting for verified time')}</p> : (cfg.wifi || cfg.mobile) && data.schedule_minute != null && <p className="tnum break-words text-xs text-ink2">{t('Saved schedule clock')} · {cfg.zone || offsetText(cfg.offset)} · {hhmm(data.schedule_minute)}</p>}
      {(['wifi', 'mobile'] as const).map(k => {
        const timer = k === 'wifi' ? wifi : mobile
        const change = k === 'wifi' ? setWifi : setMobile
        return <div key={k} className="space-y-3 border-t border-line/10 pt-4">
          <div className="flex items-center justify-between font-semibold">
            <span>{names()[k]}</span>
            <Toggle label={names()[k]} checked={!!timer} disabled={!timer && data.hardware?.[k] == null} onChange={v => change(v ? { off: 1380, on: 420 } : null)} />
          </div>
          {timer && <div className="grid grid-cols-2 gap-3">{(['off', 'on'] as const).map(event => <Field key={event} label={event === 'off' ? t('Off') : t('On')}><Input type="time" value={hhmm(timer[event])} onChange={e => { if (e.target.value) change({ ...timer, [event]: minute(e.target.value) }) }} /></Field>)}</div>}
        </div>
      })}
      {!valid && <p className="text-danger">{t('Allow at least five minutes between events')}</p>}
      <Button variant="primary" disabled={busy || !valid} onClick={async () => { if (await confirm({ title: t('Save daily schedule? Check time zone and recovery access.'), body: zone || offsetText(cfg.offset), confirmLabel: t('Save') })) await save({ ...cfg, wifi, mobile, zone: zone || undefined }) }}>{t('Save schedules')}</Button>
      {data.events.map(([ts, k, on, ok, offset = 0]) => {
        const when = civilTime(ts, offset)
        return <p key={ts + k} className="text-xs text-ink2">{when.date} {when.time} {offsetText(offset)} · {names()[k]} {on ? t('On') : t('Off')} · {ok ? '✓' : t('Unconfirmed')}</p>
      })}
    </div>
  </Card>
}
function Ranking({ data, save, busy }: { data: Data; save: Save; busy: boolean }) {
  const { data: devices } = usePoll('plus-names', api.clients, 30000)
  const cfg = data.config
  const rows = Object.keys({ ...cfg.caps, ...data.clients }).map(mac => ({ mac, c: data.clients[mac], name: devices?.find(d => d.mac.toLowerCase() === mac)?.hostname })).sort((a, b) => (b.c?.down || 0) + (b.c?.up || 0) - (a.c?.down || 0) - (a.c?.up || 0))
  const total = rows.reduce((v, { c }) => v + (c?.down || 0) + (c?.up || 0), 0)
  return <Card title={t('Wi-Fi usage ranking')}>
    <p className="mb-3 text-xs leading-5 text-ink2">{t('Since first observation, including LAN. Guest limits apply to kernel-forwarded traffic only. Offload, proxies or new addresses may bypass them.')}</p>
    {!rows.length && <p className="rounded-xl bg-surface2 p-5 text-center text-sm text-ink2">{t('No stations yet · Connect and wait 5s')}</p>}
    {data.caps_ok === false && <p className="text-danger">{t('Limits failed to apply. Save again.')}</p>}
    {rows.map(({ mac, c, name }, i) => <div key={mac} className="space-y-2 border-t border-line/10 py-4 text-sm">
      <div className="flex items-center justify-between gap-2"><strong className="truncate">{i + 1} {name || mac}</strong><strong className="tnum shrink-0">{c && (c.kbps || c.down || c.up) ? formatBytes(c.down + c.up) : '—'}</strong></div>
      <div className="h-1.5 overflow-hidden rounded-full bg-surface2"><div className="h-full rounded-full bg-gradient-to-r from-sky-400 to-teal-300" style={{ width: `${total && c ? 100 * (c.down + c.up) / total : 0}%` }} /></div>
      <div className="tnum flex flex-wrap items-center justify-between gap-2 text-xs text-ink2">
        <span>{[name ? mac : '', c?.online ? `${c.band} GHz` : t('Offline')].filter(Boolean).join(' · ')}</span>
        {c?.kbps && <span className="flex gap-2"><span className="text-accent">↓ {formatSpeed(c.kbps[0] * 125)}</span><span className="text-warn">↑ {formatSpeed(c.kbps[1] * 125)}</span></span>}
      </div>
      <div className="flex items-center justify-between gap-2"><span className="text-xs text-ink2">{t('Guest cap per direction')}</span><div className="w-32"><Select disabled={busy || (!c?.online && !cfg.caps[mac])} value={cfg.caps[mac] || 0} onChange={async e => {
        const limit = Number(e.target.value)
        const caps = { ...cfg.caps }
        if (limit) caps[mac] = limit
        else delete caps[mac]
        if (await confirm({ title: `${name || mac} · ${limit ? limit + ' Mbps' : t('Remove limit')}?`, confirmLabel: t('Apply') })) await save({ ...cfg, caps })
      }}><option value={0}>{t('Unlimited')}</option>{[1, 2, 5, 10, 20, 50, 100, 200, 500].map(v => <option key={v} value={v}>{v} Mbps</option>)}</Select></div></div>
    </div>)}
  </Card>
}
function History({ data }: { data: Data }) {
  const [hover, setHover] = useState<number | null>(null)
  if (!data.now) return <p className="text-sm text-warn">{t('Waiting for verified time')}</p>
  const samples = data.signal
  const last = samples.at(-1)
  const shown = hover != null && samples[hover] ? samples[hover] : last
  const span = Math.max(8, samples.length - 1)
  const sampleX = (i: number) => i * 318 / span + 1
  const hoverPct = hover != null && samples[hover] ? (sampleX(hover) / 320) * 100 : null
  const days = Array.from({ length: 7 }, (_, n) => Math.floor(data.now / 86400) - 6 + n)
  const peak = Math.max(1, ...Object.values(data.days))
  const pickPoint = (clientX: number, rect: DOMRect) => {
    if (!samples.length || rect.width <= 0) return
    const ratio = Math.max(0, Math.min(1, (clientX - rect.left) / rect.width))
    const idx = Math.max(0, Math.min(samples.length - 1, Math.round(ratio * span)))
    setHover(idx)
  }
  return <div className="grid gap-4 lg:grid-cols-2">
    <Card title={t('Signal · Past hour')}>
      <div className="tnum flex flex-wrap items-center gap-3 text-sm font-semibold">
        <span className="text-accent">RSRP {shown?.[1] ?? '—'} dBm</span>
        <span className="text-emerald-500">SINR {shown?.[2] ?? '—'} dB</span>
        {hover != null && shown && <span className="ml-auto rounded-md bg-surface2 px-2 py-0.5 text-xs font-medium text-ink">{clock(shown[0])}</span>}
      </div>
      <div className="my-3 flex items-stretch gap-1.5">
        <div className="tnum flex flex-col justify-between py-0.5 text-right text-[11px] leading-none text-accent/80">
          <span>-60</span><span>-100</span><span>-140</span>
        </div>
        <div
          className="relative h-28 min-w-0 flex-1 cursor-crosshair touch-none"
          onPointerMove={e => pickPoint(e.clientX, e.currentTarget.getBoundingClientRect())}
          onPointerDown={e => pickPoint(e.clientX, e.currentTarget.getBoundingClientRect())}
          onPointerLeave={() => setHover(null)}
        >
          <svg className="h-full w-full" viewBox="0 0 320 100" preserveAspectRatio="none" aria-hidden="true">
            {[10, 50, 90].map(y => <path key={y} d={`M0 ${y}H320`} stroke="currentColor" opacity=".12" vectorEffect="non-scaling-stroke" />)}
            {([1, 2] as const).map(k => <path key={k} fill="none" stroke={k === 1 ? '#599dff' : '#21c99b'} strokeWidth="2" strokeLinecap="round" vectorEffect="non-scaling-stroke" d={samples.map((row, i) => {
              const value = row[k]; if (value == null) return ''
              const prev = samples[i - 1]; const move = prev?.[k] == null || row[0] - prev[0] > 35
              return `${move ? 'M' : 'L'}${sampleX(i)},${Math.max(1, Math.min(99, k === 1 ? -value - 50 : 70 - value * 2))}h0.1`
            }).join(' ')} />)}
          </svg>
          {hoverPct != null && (
            <span
              aria-hidden="true"
              className="pointer-events-none absolute inset-y-0 w-px bg-ink/35"
              style={{ left: `${hoverPct}%` }}
            />
          )}
        </div>
        <div className="tnum flex flex-col justify-between py-0.5 text-left text-[11px] leading-none text-emerald-500/80">
          <span>+30</span><span>+10</span><span>-10</span>
        </div>
      </div>
      <div className="flex justify-between text-xs text-ink2"><span>{samples[0] && clock(samples[0][0])}</span><span>{shown?.slice(3).filter(v => v != null).join(' · ')}</span><span>{last && clock(last[0])}</span></div>
    </Card>
    <Card title={t('7-day mobile usage · UTC')}>
      <div className="flex justify-between gap-1 text-center text-[11px] text-ink2">{days.map(d => {
        const v = data.days[d]
        return <div key={d} className="flex min-w-0 flex-1 flex-col items-center gap-2"><div className="flex h-24 w-4 items-end rounded-lg bg-surface2"><div className="w-full rounded-lg bg-accent/80" style={{ height: `${v ? Math.max(3, v / peak * 100) : 0}%` }} /></div><span>{new Date(d * 86400000).toISOString().slice(5, 10)}</span><span className="tnum">{v == null ? '—' : formatBytes(v)}</span></div>
      })}</div>
    </Card>
  </div>
}
function Tools({ data, refresh }: { data: Data; refresh: () => void }) {
  const [busy, setBusy] = useState<Target | null>(null)
  const [speed, setSpeed] = useState('')
  const [scan, setScan] = useState<Data['neighbors'] | null>(null)
  async function run(target: Target) {
    const on = !data.hardware?.[target]
    const title = target === 'speed' ? t('Download 5 MB from Cloudflare? May use mobile data.') : target === 'scan' ? t('Scan neighbors? May briefly interrupt service.') : target === 'reconnect' ? t('Request a cellular reconnect?') : `${names()[target]} · ${on ? t('Enable') : t('Disable')}? ${t('May disconnect you.')}`
    if (!await confirm({ title, confirmLabel: t('Continue'), danger: target === 'wifi' || target === 'mobile' })) return
    setBusy(target)
    try {
      const res = await post('/api/monitor/action', { target, on })
      if (target === 'speed') setSpeed(`${Number(res.mbps).toFixed(2)} Mbps · TTFB ${Math.round(Number(res.ttfb))} ms`)
      else if (target === 'scan') setScan(res.neighbors as Data['neighbors'])
      else toast(t('Request sent'))
    } catch (e) { toastError(e, t('Action not confirmed')) } finally { refresh(); setBusy(null) }
  }
  const rows = Object.entries(scan || data.neighbors || {}).filter(([, v]) => v && String(v).trim())
  return <div className="grid gap-4 lg:grid-cols-2">
    <Card title={t('Device controls')}>
      {(['wifi', 'mobile', 'nfc', 'power'] as const).map(k => <div key={k} className="flex items-center justify-between border-b border-line/10 py-2 text-sm"><strong>{names()[k]}</strong><Button disabled={!!busy || data.hardware?.[k] == null} loading={busy === k} variant={data.hardware?.[k] ? 'primary' : 'subtle'} onClick={() => run(k)}>{data.hardware?.[k] == null ? '—' : data.hardware[k] ? t('On') : t('Off')}</Button></div>)}
    </Card>
    <Card title={t('Diagnostics')}>
      <div className="flex flex-wrap gap-2">{(['speed', 'scan', 'reconnect'] as const).map(k => <Button disabled={!!busy} key={k} loading={busy === k} onClick={() => run(k)}>{names()[k]}</Button>)}</div>
      {speed && <p className="tnum mt-4 text-sm text-accent">{speed}</p>}
      <p className="mt-4 text-xs font-medium text-ink2">{t('Neighbors · Firmware report')}</p>
      {rows.length > 0 && (
        <div className="mt-2 space-y-2">
          {rows.map(([k, value]) => {
            const entries = typeof value === 'string'
              ? value.split(';').map(s => s.trim()).filter(Boolean)
              : [JSON.stringify(value)]
            return (
              <div key={k} className="rounded-lg border border-line/8 bg-surface2/50 px-3 py-2">
                <p className="font-mono text-[11px] font-semibold text-ink2">{k}</p>
                <div className="tnum mt-1 space-y-1 font-mono text-[11px] text-ink">
                  {entries.map((entry, idx) => (
                    <div key={idx} className="flex flex-wrap gap-x-2 gap-y-0.5 break-all border-t border-line/6 pt-1 first:border-0 first:pt-0">
                      {entry.split(',').map((part, j) => (
                        <span key={j} className={j === 0 ? 'font-semibold text-accent' : 'text-ink2'}>{part.trim()}</span>
                      ))}
                    </div>
                  ))}
                </div>
              </div>
            )
          })}
        </div>
      )}
      {!rows.length && <p className="mt-2 text-sm text-ink2">{t('No neighbor data')}</p>}
    </Card>
  </div>
}
export default function Plus() {
  const { data, error, refresh, mutate } = usePoll('monitor', read, 6000)
  const [busy, setBusy] = useState(false)
  const [tab, setTab] = useState<'usage' | 'timers' | 'guard' | 'tools'>('usage')
  async function save(config: Config) {
    setBusy(true)
    try { mutate(await put(url, config) as unknown as Data); toast(t('Saved')) } catch (e) { toastError(e, t('Save failed')); refresh() } finally { setBusy(false) }
  }
  return <div className="space-y-4">
    <PageHeader title={t('Monitor')} sub={t('Live clients, mobile usage and automation')} />
    <Tabs tabs={[{ id: 'usage', label: t('Usage & caps') }, { id: 'timers', label: t('Schedules') }, { id: 'guard', label: t('Smart guards') }, { id: 'tools', label: t('Device tools') }]} active={tab} onChange={setTab} />
    {(error || data?.stale) && <p className="text-sm text-danger">{error || t('Readings stale')}</p>}
    {tab === 'guard' ? <AutomationTab /> : !data ? <Skeleton className="h-52" /> : tab === 'usage' ? <><History data={data} /><Ranking data={data} save={save} busy={busy} /></> : tab === 'timers' ? <Schedules key={data.config.revision} data={data} save={save} busy={busy} /> : <Tools data={data} refresh={refresh} />}
  </div>
}
