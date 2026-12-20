import { useState } from 'react'
import { get, put } from '../../data/client'
import { browserZone, civilTime, offsetText, regions, zoneEdit, type ClockReport, type ZoneConfig, type ZoneMode } from '../../data/clock'
import { usePoll } from '../../data/poll'
import { formatDuration } from '../../format'
import { N_, t, tm } from '../../i18n'
import { Button, Field, Input, Select } from '../../ui/controls'
import { Card, Chip, Row } from '../../ui/primitives'
import { toast, toastError } from '../../ui/feedback'

const url = '/api/system/clock'
const read = async () => await get(url) as unknown as ClockReport
const states = { verified: N_('UTC verified'), holdover: N_('Using last sync'), waiting: N_('Awaiting time sync'), skew: N_('System clock drift') }
const sources = { network: N_('Carrier + IP'), ip: N_('IP agreement'), carrier: N_('Carrier offset'), manual: N_('Manual selection'), legacy: N_('Previous adjustment'), unknown: N_('Locating time zone') }

function ZoneForm({ report, save }: { report: ClockReport; save: (edit: ZoneConfig) => Promise<void> }) {
  const { config, location } = report
  const [mode, choose] = useState(config.mode)
  const [zone, setZone] = useState(config.zone || browserZone())
  const [offset, setOffset] = useState(report.offset ?? config.offset ?? 0)
  const [busy, setBusy] = useState(false)
  return <form className="space-y-3" onSubmit={async e => {
    e.preventDefault()
    if (busy) return
    setBusy(true)
    try { await save(zoneEdit(config.revision, mode, zone, offset)) } finally { setBusy(false) }
  }}>
    <Field label={t('Time zone mode')}>
      <Select disabled={busy} value={mode} onChange={e => choose(e.target.value as ZoneMode)}>
        <option value="auto">{t('Automatic · Follow the network')}</option>
        <option value="region">{t('City · Follow daylight saving')}</option>
        <option value="fixed">{t('Fixed UTC offset')}</option>
      </Select>
    </Field>
    {mode === 'auto' && <p className="text-xs leading-5 text-ink2">{t('On reconnect, compare the carrier with the physical uplink’s IP time zone. IP services see the public IP; no SIM or Wi-Fi identifiers are sent. Choose a city to stop IP lookups.')}</p>}
    {mode === 'region' && <>
      <Field label={t('City or IANA time zone')} hint={t('The city stays fixed when you travel. Its daylight-saving rules apply automatically.')}>
        <Input list="clock-regions" disabled={busy} required maxLength={64} value={zone} onChange={e => setZone(e.target.value)} autoCorrect="off" spellCheck={false} />
        <datalist id="clock-regions">{regions(config.zone, location.ip_zone).map(z => <option key={z} value={z} />)}</datalist>
      </Field>
      <Button className="max-w-full" type="button" size="sm" disabled={busy} onClick={() => setZone(browserZone())}><span className="truncate">{t('Use browser zone')} · {browserZone()}</span></Button>
    </>}
    {mode === 'fixed' && <Field label={t('Offset in minutes · No daylight saving')} hint={offsetText(Number.isFinite(offset) ? offset : null)}>
      <Input disabled={busy} type="number" min={-840} max={840} step={1} required value={Number.isFinite(offset) ? offset : ''} onChange={e => setOffset(e.target.valueAsNumber)} />
    </Field>}
    <Button type="submit" loading={busy} variant="primary">{t('Save time zone')}</Button>
  </form>
}

export function ClockSummary({ onManage }: { onManage?: () => void }) {
  const { data, error } = usePoll('clock', read, 5000)
  const title = t('Device time & zone')
  if (!data?.config || !data.location) return error ? <Card title={title}><p className="text-sm text-danger">{tm(error)}</p></Card> : null
  const { config, state, utc, offset } = data
  const local = civilTime(utc, offset)
  return <Card title={title} action={<Chip tone={state === 'verified' && !error ? 'ok' : 'warn'}>{error ? t('Readings stale') : t(states[state])}</Chip>}>
    <div className="flex flex-wrap items-center justify-between gap-3 rounded-xl bg-surface2 px-4 py-3 text-[13px]">
      <div className="tnum"><strong className="block text-2xl font-semibold tracking-tight">{local.time}</strong><span className="text-xs text-ink2">{local.date}</span></div>
      <div className="min-w-0 flex-1 sm:flex-none"><strong className="block break-words text-accent">{config.zone || offsetText(offset)}</strong><span className="text-xs text-ink2">{config.zone && `${offsetText(offset)} · `}{t(sources[config.source])}</span></div>
      {onManage && <Button size="sm" variant="outline" onClick={onManage}>{t('Manage time & zone')}</Button>}
    </div>
  </Card>
}

export default function ClockCard() {
  const { data, error, mutate, refresh } = usePoll('clock', read, 5000)
  const title = t('Device time & zone')
  if (!data?.config || !data.location) return error ? <Card title={title}><p className="text-sm text-danger">{tm(error)}</p></Card> : null
  const { config, location, state, utc, offset } = data
  const local = civilTime(utc, offset)
  const automatic = config.mode === 'auto'
  const show = async (edit: ZoneConfig) => {
    try { mutate(await put(url, edit) as unknown as ClockReport); toast(t('Saved'), 'ok') }
    catch (e) { toastError(e, t('Save failed')); refresh() }
  }
  return <Card title={title} action={<Chip tone={state === 'verified' && !error ? 'ok' : 'warn'}>{error ? t('Readings stale') : t(states[state])}</Chip>}>
    <div className="space-y-4 text-[13px]">
      <div className="flex flex-wrap items-center justify-between gap-3 rounded-xl bg-surface2 px-4 py-3">
        <div className="tnum"><strong className="block text-3xl font-semibold tracking-tight">{local.time}</strong><span className="text-xs text-ink2">{local.date}</span></div>
        <div className="min-w-0"><strong className="block break-words text-accent">{config.zone || offsetText(offset)}</strong><span className="text-xs text-ink2">{config.zone && `${offsetText(offset)} · `}{t(sources[config.source])}</span></div>
      </div>
      {error && <p role="alert" className="text-danger">{tm(error)}</p>}
      {state === 'waiting' && <p className="text-warn">{t('The screen clock and daily schedules wait for verified UTC.')}</p>}
      {automatic && (location.checking || location.pending) && <p className="text-ink2">{t('Checking the new network before switching zones…')}</p>}
      {automatic && location.conflict && <p className="text-warn">{t('Time zone sources disagree. The IP result was not applied.')}</p>}
      {automatic && location.save_failed && <p role="alert" className="text-danger">{t('Save failed')}</p>}
      <details className="text-ink2">
        <summary className="cursor-pointer">{t('Time sources & corrections')}</summary>
        <div className="mt-2 space-y-1">
          <Row label={t('Last verified')} value={data.age == null ? '—' : t('{elapsed} ago', { elapsed: formatDuration(data.age) })} />
          <Row label={t('Clock difference')} value={data.skew == null ? '—' : `${data.skew} s`} />
          <Row label={t('Corrections since start')} value={`${data.corrections}${data.last_delta != null ? ` · ${data.last_delta > 0 ? '+' : ''}${data.last_delta} s` : ''}`} />
          {automatic && <>
            <Row label={t('Carrier offset')} value={offsetText(location.carrier)} />
            <Row wrap label={location.uplink === 'relay' ? t('Relay IP zone') : location.uplink === 'mobile' ? t('Mobile IP zone') : t('IP time zone')} value={location.ip_zone || '—'} />
          </>}
        </div>
      </details>
      <ZoneForm key={config.revision} report={data} save={show} />
    </div>
  </Card>
}
