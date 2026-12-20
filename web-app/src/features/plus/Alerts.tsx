import { useState } from 'react'
import { api } from '../../data/api'
import { usePoll } from '../../data/poll'
import { N_, t } from '../../i18n'
import type { AlertConfigData, AlertEvents } from '../../types'
import { Button, Field, Input, Select, Toggle } from '../../ui/controls'
import { toast, toastError } from '../../ui/feedback'
import { Chip } from '../../ui/primitives'

const CHANNELS: { value: AlertConfigData['webhook_kind']; label: string }[] = [
  { value: '', label: N_('None') },
  { value: 'json', label: N_('Generic JSON Webhook') },
  { value: 'feishu', label: N_('Feishu Bot') },
  { value: 'wecom', label: N_('WeCom / DingTalk Bot') },
  { value: 'telegram', label: N_('Telegram Bot') },
  { value: 'ntfy', label: N_('ntfy') },
]

const EVENT_ROWS: { key: keyof AlertEvents; label: string }[] = [
  { key: 'sms', label: N_('New unread SMS') },
  { key: 'sms_preview', label: N_('Include OTP or SMS snippet') },
  { key: 'quota', label: N_('Mobile allowance 80% / 95%') },
  { key: 'battery_low', label: N_('Low battery (≤ 20%)') },
  { key: 'overheat', label: N_('Battery / CPU overheat') },
  { key: 'relay_fallback', label: N_('Wi-Fi relay offline / fallback') },
  { key: 'new_client', label: N_('New unknown Wi-Fi client') },
  { key: 'watchdog', label: N_('Watchdog auto-reconnect') },
  { key: 'otg_cutoff', label: N_('OTG battery-floor cutoff') },
]

export function Alerts() {
  const { data, mutate, refresh } = usePoll('alerts-config', api.alertsConfigGet, 20000)
  const [barkUrlDraft, setBarkUrlDraft] = useState<string | null>(null)
  const [barkKey, setBarkKey] = useState('')
  const [kindDraft, setKindDraft] = useState<AlertConfigData['webhook_kind'] | null>(null)
  const [webhookUrl, setWebhookUrl] = useState('')
  const [tgToken, setTgToken] = useState('')
  const [tgChatDraft, setTgChatDraft] = useState<string | null>(null)
  const [eventsDraft, setEventsDraft] = useState<AlertEvents | null>(null)
  const [busy, setBusy] = useState(false)

  if (!data) return null
  const barkUrl = barkUrlDraft ?? (data.bark_url || 'https://api.day.app')
  const kind = kindDraft ?? data.webhook_kind
  const tgChat = tgChatDraft ?? (data.tg_chat_id || '')
  const events = eventsDraft ?? data.events

  async function save(clear?: 'bark' | 'webhook') {
    setBusy(true)
    try {
      const payload: Record<string, unknown> = {
        bark_url: barkUrl.trim(),
        webhook_kind: clear === 'webhook' ? '' : kind,
        tg_chat_id: clear === 'webhook' ? '' : tgChat.trim(),
        events,
      }
      if (clear === 'bark') payload.bark_key = ''
      else if (barkKey.trim()) payload.bark_key = barkKey.trim()
      if (clear === 'webhook') {
        payload.webhook_url = ''
        payload.tg_token = ''
      } else {
        if (webhookUrl.trim()) payload.webhook_url = webhookUrl.trim()
        if (tgToken.trim()) payload.tg_token = tgToken.trim()
      }
      const next = await api.alertsConfigSet(payload)
      mutate(next)
      setBarkUrlDraft(null)
      setKindDraft(null)
      setTgChatDraft(null)
      setEventsDraft(null)
      setBarkKey('')
      setWebhookUrl('')
      setTgToken('')
      toast(t('Notification settings saved'), 'ok')
    } catch (e) {
      toastError(e, t('Request failed'))
    } finally {
      setBusy(false)
    }
  }

  async function sendTest() {
    setBusy(true)
    try {
      mutate(await api.alertsTest())
      toast(t('Test notification delivered'), 'ok')
    } catch (e) {
      toastError(e, t('Request failed'))
      refresh()
    } finally {
      setBusy(false)
    }
  }

  return (
    <details className="rounded-2xl border border-line/10 bg-surface p-4 text-sm text-ink shadow-card">
      <summary className="flex cursor-pointer flex-wrap items-center justify-between gap-2 font-semibold">
        <span>{t('Event notifications · Bark / Webhook / Bot')}</span>
        <span className="flex items-center gap-1.5">
          <Chip tone={data.enabled ? 'ok' : 'default'}>{data.enabled ? t('On') : t('Off')}</Chip>
          {data.last_ok === false && <Chip tone="warn">{t('Last push failed')}</Chip>}
        </span>
      </summary>

      <div className="mt-4 space-y-4">
        <p className="text-xs leading-5 text-ink2">
          {t('Push SMS, quota, battery, overheat, relay fallback and watchdog events to Bark (official or self-hosted), Webhook, Telegram, Feishu, WeCom or ntfy. Saved secrets are never displayed back.')}
        </p>

        <div className="space-y-2.5 rounded-xl bg-surface2/60 p-3">
          <div className="flex items-center justify-between gap-2">
            <span className="text-xs font-semibold text-ink">{t('Bark')}</span>
            <div className="flex items-center gap-2">
              {data.has_bark_key && <Chip tone="ok">{t('Configured')}</Chip>}
              {data.has_bark_key && (
                <Button size="sm" variant="ghost" disabled={busy} onClick={() => save('bark')}>
                  {t('Clear')}
                </Button>
              )}
            </div>
          </div>
          <div className="grid gap-2.5 sm:grid-cols-2">
            <Field label={t('Bark server URL')}>
              <Input value={barkUrl} onChange={(e) => setBarkUrlDraft(e.target.value)} placeholder="https://api.day.app" />
            </Field>
            <Field label={t('Bark device key')}>
              <Input
                type="password"
                autoComplete="off"
                value={barkKey}
                onChange={(e) => setBarkKey(e.target.value)}
                placeholder={data.has_bark_key ? t('Leave blank to keep saved key') : t('Bark device key (not a URL)')}
              />
            </Field>
          </div>
        </div>

        <div className="space-y-2.5 rounded-xl bg-surface2/60 p-3">
          <div className="flex items-center justify-between gap-2">
            <span className="text-xs font-semibold text-ink">{t('Webhook / Bot channel')}</span>
            <div className="flex items-center gap-2">
              {(data.has_webhook_url || data.has_tg_token) && data.webhook_kind && <Chip tone="ok">{t('Configured')}</Chip>}
              {data.webhook_kind && (
                <Button size="sm" variant="ghost" disabled={busy} onClick={() => save('webhook')}>
                  {t('Clear')}
                </Button>
              )}
            </div>
          </div>
          <Field label={t('Channel type')}>
            <Select value={kind} onChange={(e) => setKindDraft(e.target.value as AlertConfigData['webhook_kind'])}>
              {CHANNELS.map((c) => (
                <option key={c.value} value={c.value}>{t(c.label)}</option>
              ))}
            </Select>
          </Field>
          {kind && kind !== 'telegram' && (
            <Field label={t('Webhook URL')}>
              <Input
                type="password"
                autoComplete="off"
                value={webhookUrl}
                onChange={(e) => setWebhookUrl(e.target.value)}
                placeholder={data.has_webhook_url ? t('Leave blank to keep saved URL') : 'https://...'}
              />
            </Field>
          )}
          {kind === 'telegram' && (
            <div className="grid gap-2.5 sm:grid-cols-2">
              <Field label={t('Bot token')}>
                <Input
                  type="password"
                  autoComplete="off"
                  value={tgToken}
                  onChange={(e) => setTgToken(e.target.value)}
                  placeholder={data.has_tg_token ? t('Leave blank to keep saved token') : '123456:ABC...'}
                />
              </Field>
              <Field label={t('Chat ID')}>
                <Input value={tgChat} onChange={(e) => setTgChatDraft(e.target.value)} placeholder="-100123456789" />
              </Field>
            </div>
          )}
        </div>

        <div>
          <p className="mb-2 text-xs font-semibold text-ink2">{t('Subscribed events')}</p>
          <div className="grid gap-x-6 gap-y-1.5 sm:grid-cols-2">
            {EVENT_ROWS.map((row) => (
              <div key={row.key} className="flex min-h-9 items-center justify-between gap-2 border-b border-line/8 py-1 text-xs">
                <span className="text-ink">{t(row.label)}</span>
                <Toggle
                  label={t(row.label)}
                  checked={events[row.key]}
                  disabled={busy}
                  onChange={(v) => setEventsDraft({ ...events, [row.key]: v })}
                />
              </div>
            ))}
          </div>
        </div>

        <div className="flex flex-wrap gap-2">
          <Button variant="primary" loading={busy} onClick={() => save()}>
            {t('Save notifications')}
          </Button>
          {data.enabled && (
            <Button variant="outline" disabled={busy} onClick={sendTest}>
              {t('Test push')}
            </Button>
          )}
        </div>
      </div>
    </details>
  )
}
