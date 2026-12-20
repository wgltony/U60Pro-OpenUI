import { useState } from 'react'
import { api } from '../../data/api'
import { usePoll } from '../../data/poll'
import { ago } from '../../format'
import { N_, t } from '../../i18n'
import type { AutomationData } from '../../types'
import { Button, Field, Select, Toggle } from '../../ui/controls'
import { toast, toastError } from '../../ui/feedback'
import { Card, Chip, Skeleton } from '../../ui/primitives'
import { Alerts } from './Alerts'

const PROFILES: { id: 'commute' | 'hotel' | 'eco' | 'desk'; title: string; desc: string }[] = [
  { id: 'commute', title: N_('Commute'), desc: N_('5G Auto · 80% + thermal protect · 100% Wi-Fi · Clash rule') },
  { id: 'hotel', title: N_('Hotel relay'), desc: N_('Relay zero-leak on · 50% Wi-Fi · 80% + thermal protect') },
  { id: 'eco', title: N_('Eco power save'), desc: N_('4G LTE · 25% Wi-Fi · 40% screen · 15m idle save') },
  { id: 'desk', title: N_('Full-speed desk'), desc: N_('5G Auto · 100% Wi-Fi · 80% + thermal · clean bloat & cache') },
]

export default function AutomationTab() {
  const { data, mutate, refresh } = usePoll('automation', api.automationGet, 15000)
  const [draft, setDraft] = useState<Partial<AutomationData['config']> | null>(null)
  const [busy, setBusy] = useState(false)
  const [profileBusy, setProfileBusy] = useState<string | null>(null)

  if (!data) return <Skeleton className="h-64" />
  const cfg = { ...data.config, ...(draft ?? {}) }
  const st = data.status
  const dirty = draft != null && JSON.stringify(cfg) !== JSON.stringify(data.config)

  async function save() {
    setBusy(true)
    try {
      const next = await api.automationSet({
        otg_floor_pct: cfg.otg_floor_pct,
        watchdog_enabled: cfg.watchdog_enabled,
        watchdog_fail_threshold: cfg.watchdog_fail_threshold,
        watchdog_cooldown_mins: cfg.watchdog_cooldown_mins,
        relay_no_leak: cfg.relay_no_leak,
        idle_save_mins: cfg.idle_save_mins,
      })
      mutate(next)
      setDraft(null)
      toast(t('Automation settings saved'), 'ok')
    } catch (e) {
      toastError(e, t('Save failed'))
    } finally {
      setBusy(false)
    }
  }

  async function runProfile(id: 'commute' | 'hotel' | 'eco' | 'desk') {
    setProfileBusy(id)
    try {
      await api.automationProfile(id)
      setDraft(null)
      refresh()
      toast(t('Scene profile applied'), 'ok')
    } catch (e) {
      toastError(e, t('Request failed'))
    } finally {
      setProfileBusy(null)
    }
  }

  return (
    <div className="space-y-4">
      <Card title={t('Scene profiles')}>
        <p className="mb-3 text-xs text-ink2">
          {t('Apply coordinated radio, charge, Wi-Fi and power presets in one tap. Also reachable from the device screen Control Center.')}
        </p>
        <div className="grid gap-2.5 sm:grid-cols-2">
          {PROFILES.map((p) => {
            const active = data.config.active_profile === p.id
            return (
              <div
                key={p.id}
                className={`flex items-center justify-between gap-3 rounded-xl border p-3 ${
                  active ? 'border-accent/35 bg-accent/6' : 'border-line/10 bg-surface2/50'
                }`}
              >
                <div className="min-w-0">
                  <div className="flex items-center gap-2">
                    <p className="text-[13px] font-semibold text-ink">{t(p.title)}</p>
                    {active && <Chip tone="accent">{t('Active')}</Chip>}
                  </div>
                  <p className="mt-0.5 text-[11px] leading-snug text-ink2">{t(p.desc)}</p>
                </div>
                <Button
                  size="sm"
                  variant={active ? 'outline' : 'primary'}
                  loading={profileBusy === p.id}
                  disabled={!!profileBusy || busy}
                  onClick={() => runProfile(p.id)}
                >
                  {t('Apply')}
                </Button>
              </div>
            )
          })}
        </div>
      </Card>

      <Card title={t('Smart guards & power automation')}>
        <div className="space-y-4 text-[13px]">
          <div className="grid gap-4 sm:grid-cols-2">
            <Field
              label={t('OTG powerbank battery floor')}
              hint={
                st.otg_cutoffs > 0
                  ? t('Automatically turns off reverse USB charging at this level · cut off {n} times', { n: st.otg_cutoffs })
                  : t('Automatically turns off reverse USB charging so the router stays online.')
              }
            >
              <Select
                disabled={busy}
                value={cfg.otg_floor_pct}
                onChange={(e) => setDraft({ ...draft, otg_floor_pct: Number(e.target.value) })}
              >
                <option value={0}>{t('Off')}</option>
                {[20, 30, 40, 50, 60].map((v) => (
                  <option key={v} value={v}>{v}%</option>
                ))}
              </Select>
            </Field>

            <Field
              label={t('Zero-client Wi-Fi power save')}
              hint={
                st.idle_power_saving
                  ? t('Active now — TX power lowered to 25% until a client connects.')
                  : t('Drop Wi-Fi TX power to 25% after no clients stay connected; restores immediately on reconnect.')
              }
            >
              <Select
                disabled={busy}
                value={cfg.idle_save_mins}
                onChange={(e) => setDraft({ ...draft, idle_save_mins: Number(e.target.value) })}
              >
                <option value={0}>{t('Off')}</option>
                {[10, 15, 30, 60, 120].map((m) => (
                  <option key={m} value={m}>{t('{n} minutes', { n: m })}</option>
                ))}
              </Select>
            </Field>
          </div>

          <div className="flex items-start justify-between gap-3 border-t border-line/10 pt-3">
            <div>
              <div className="flex flex-wrap items-center gap-2">
                <p className="font-semibold text-ink">{t('Relay zero-mobile-leak guard')}</p>
                {st.relay_mobile_paused && <Chip tone="warn">{t('Mobile paused')}</Chip>}
              </div>
              <p className="mt-0.5 text-xs text-ink2">
                {t('Pause cellular data automatically whenever Wi-Fi relay is enabled but offline, preventing surprise roaming usage.')}
              </p>
            </div>
            <Toggle
              label={t('Relay zero-mobile-leak guard')}
              checked={cfg.relay_no_leak}
              disabled={busy}
              onChange={(v) => setDraft({ ...draft, relay_no_leak: v })}
            />
          </div>

          <div className="space-y-3 border-t border-line/10 pt-3">
            <div className="flex items-start justify-between gap-3">
              <div>
                <div className="flex flex-wrap items-center gap-2">
                  <p className="font-semibold text-ink">{t('Cellular stall watchdog')}</p>
                  {st.watchdog_triggers > 0 && (
                    <Chip tone="accent">
                      {t('Recovered {n}× · {when}', { n: st.watchdog_triggers, when: ago(st.watchdog_last_ts) })}
                    </Chip>
                  )}
                </div>
                <p className="mt-0.5 text-xs text-ink2">
                  {t('When cellular download stays idle, run lightweight TCP probes and auto-reconnect if connectivity stalls.')}
                </p>
              </div>
              <Toggle
                label={t('Cellular stall watchdog')}
                checked={cfg.watchdog_enabled}
                disabled={busy}
                onChange={(v) => setDraft({ ...draft, watchdog_enabled: v })}
              />
            </div>
            {cfg.watchdog_enabled && (
              <div className="grid gap-3 sm:grid-cols-2">
                <Field label={t('Failures before reconnect')}>
                  <Select
                    disabled={busy}
                    value={cfg.watchdog_fail_threshold}
                    onChange={(e) => setDraft({ ...draft, watchdog_fail_threshold: Number(e.target.value) })}
                  >
                    {[2, 3, 4, 5, 6].map((n) => (
                      <option key={n} value={n}>{n}</option>
                    ))}
                  </Select>
                </Field>
                <Field label={t('Cooldown between reconnects')}>
                  <Select
                    disabled={busy}
                    value={cfg.watchdog_cooldown_mins}
                    onChange={(e) => setDraft({ ...draft, watchdog_cooldown_mins: Number(e.target.value) })}
                  >
                    {[5, 10, 15, 30, 60].map((m) => (
                      <option key={m} value={m}>{t('{n} minutes', { n: m })}</option>
                    ))}
                  </Select>
                </Field>
              </div>
            )}
          </div>

          <div className="flex items-center gap-3 pt-1">
            <Button variant="primary" loading={busy} disabled={!dirty} onClick={save}>
              {t('Save automation')}
            </Button>
            {dirty && <span className="text-xs text-ink3">{t('Unsaved changes')}</span>}
          </div>
        </div>
      </Card>

      <Alerts />
    </div>
  )
}
