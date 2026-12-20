import { useEffect, useState } from 'react'
import { api } from '../../data/api'
import { ApiError } from '../../data/client'
import { N_, t, tm } from '../../i18n'
import type { EarthSettings } from '../../types'
import { Button, Input, Toggle } from '../../ui/controls'
import { Card } from '../../ui/primitives'
import { toast } from '../../ui/feedback'

const switches = [
  ['midnight', N_('Midnight background')],
  ['reduce_motion', N_('Reduce glow animations')],
  ['byte_rates', N_('Display speed in bytes per second')],
  ['system_card', N_('Show CPU and memory instead of battery')],
  ['hide_names', N_('Hide network and client names on dashboards')],
  ['sms_preview', N_('Allow SMS OTP preview on device screen')],
  ['skip_glance', N_('Skip the wake summary')],
  ['classic', N_('Use the classic menu by default')],
] as const

export default function EarthCard() {
  const [saved, setSaved] = useState<EarthSettings | null>(null)
  const [draft, set] = useState<EarthSettings | null>(null)
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState('')
  const [reload, retry] = useState(0)
  useEffect(() => {
    let cancelled = false
    api.earth().then(d => {
      if (!cancelled) { setSaved(d); set(d); setError('') }
    }).catch(e => {
      // The legacy agent has no Earth endpoint.
      if (!cancelled && !(e instanceof ApiError && e.status === 404)) setError(tm(e.message))
    })
    return () => { cancelled = true }
  }, [reload])
  if (!draft && !error) return null
  const dirty = !!draft && !!saved && JSON.stringify(draft) !== JSON.stringify(saved)
  return <Card title={t('Earth · Dashboard and alerts')}>
    {error && <div className="mb-3 flex items-center justify-between text-sm text-danger" role="alert">{error}<Button disabled={busy} onClick={() => { set(null); retry(n => n + 1) }}>{t('Reload')}</Button></div>}
    {draft && <form className="space-y-4 text-[13px]" onSubmit={async e => {
      e.preventDefault()
      if (busy || !dirty) return
      setBusy(true)
      try {
        const next = await api.saveEarth(draft)
        setSaved(next); set(next); setError(''); toast(t('Dashboard preferences saved'), 'ok')
      } catch (e) { setError(tm(e instanceof Error ? e.message : String(e))) }
      finally { setBusy(false) }
    }}>
      <p className="text-ink2">{t('Select Main menu as the startup page. Swipe sideways to change dashboards, or open Classic Menu from Control Center.')}</p>
      <div className="grid gap-x-8 gap-y-2 sm:grid-cols-2">
        {switches.map(([k, label]) => <div key={k} className="flex min-h-11 items-center justify-between gap-3 border-b border-line/10">
          {t(label)}<Toggle label={t(label)} checked={Boolean(draft[k])} disabled={busy} onChange={v => set({ ...draft, [k]: v })}/>
        </div>)}
      </div>
      <label className="block space-y-2">
        <span>{t('Mobile allowance (GB)')}</span>
        <Input type="number" required step={1} min={0} max={100000} disabled={busy} value={Number.isFinite(draft.budget_gb) ? draft.budget_gb : ''} onChange={e => set({ ...draft, budget_gb: e.target.valueAsNumber })}/>
        <span className="block text-xs text-ink2">{t('0 disables alerts. At 80% and 95% of the device billing cycle we warn without disconnecting.')}</span>
      </label>
      <div className="flex flex-wrap items-center gap-3">
        <Button type="submit" variant="primary" disabled={busy || !dirty}>{t('Save dashboard')}</Button>
        <span className="text-xs text-ink3">{dirty ? t('Unsaved changes') : t('Settings saved on device')}</span>
      </div>
    </form>}
  </Card>
}
