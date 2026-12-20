import { useEffect, useRef, useState } from 'react'
import { QRCodeSVG } from 'qrcode.react'
import { api } from '../../data/api'
import { usePoll } from '../../data/poll'
import { formatDuration } from '../../format'
import { t } from '../../i18n'
import { Button, Field, Input, Select, Toggle } from '../../ui/controls'
import { toast, toastError } from '../../ui/feedback'
import { Card, Chip } from '../../ui/primitives'

function GuestQr({ ssid }: { ssid: string }) {
  const [code, setCode] = useState('')
  const [pending, setPending] = useState(false)
  const generation = useRef(0)
  useEffect(() => {
    const invalidate = () => { generation.current++ }
    const hide = () => { invalidate(); setCode(''); setPending(false) }
    const timer = code ? window.setTimeout(hide, 60000) : undefined
    document.addEventListener('visibilitychange', hide)
    return () => { invalidate(); window.clearTimeout(timer); document.removeEventListener('visibilitychange', hide) }
  }, [code])
  async function reveal() {
    const id = ++generation.current
    setPending(true)
    try {
      const value = await api.guestWifiQr()
      if (id === generation.current && !document.hidden) setCode(value)
    } catch (err) { toastError(err, t('Not broadcasting')) }
    finally { if (id === generation.current) setPending(false) }
  }
  return code ? (
    <div className="flex flex-wrap items-center gap-3 rounded-xl bg-surface2/70 p-3">
      <QRCodeSVG value={code} size={160} level="M" marginSize={4} title={t('Join {ssid}', { ssid })} />
      <div className="flex-1 space-y-2 text-xs text-ink2">
        <p>{t('Point a phone camera at the code. It hides itself in {n} s.', { n: 60 })}</p>
        <Button onClick={() => setCode('')}>{t('Hide')}</Button>
      </div>
    </div>
  ) : <Button loading={pending} onClick={() => void reveal()}>{t('Show guest QR')}</Button>
}

export default function GuestWifiCard() {
  const { data, mutate } = usePoll('guest-wifi', api.guestWifiGet, 15000)
  const [ssidDraft, setSsidDraft] = useState<string | null>(null)
  const [password, setPassword] = useState('')
  const [band2gDraft, setBand2gDraft] = useState<boolean | null>(null)
  const [band5gDraft, setBand5gDraft] = useState<boolean | null>(null)
  const [isolateDraft, setIsolateDraft] = useState<boolean | null>(null)
  const [limitDraft, setLimitDraft] = useState<number | null>(null)
  const [durationDraft, setDurationDraft] = useState<number | null>(null)
  const [busy, setBusy] = useState(false)

  if (!data || !data.supported) return null

  const ssid = ssidDraft ?? data.ssid
  const band2g = band2gDraft ?? (data.enabled ? data.band_2g : true)
  const band5g = band5gDraft ?? data.band_5g
  const isolate = isolateDraft ?? (!data.enabled || data.isolate)
  const limitMbps = limitDraft ?? data.limit_mbps
  const durationMins = durationDraft ?? (data.enabled ? data.duration_mins : data.duration_mins || 120)

  async function apply(patch: Record<string, unknown>, okText: string) {
    setBusy(true)
    try {
      const next = await api.guestWifiSet(patch)
      mutate(next)
      setSsidDraft(null)
      setBand2gDraft(null)
      setBand5gDraft(null)
      setIsolateDraft(null)
      setLimitDraft(null)
      setDurationDraft(null)
      setPassword('')
      toast(okText, 'ok')
    } catch (e) {
      toastError(e, t('Save failed'))
    } finally {
      setBusy(false)
    }
  }

  const valid = !!ssid.trim() && (band2g || band5g) && (password ? /^[ -~]{8,63}$/.test(password) : data.has_password)
  const settings = { ssid: ssid.trim(), band_2g: band2g, band_5g: band5g, isolate, limit_mbps: limitMbps,
    duration_mins: durationMins, ...(password ? { password } : {}) }

  return (
    <Card
      title={t('Guest hotspot')}
      action={
        <div className="flex items-center gap-2">
          {data.enabled && data.remaining_secs > 0 && (
            <Chip tone="accent">{t('{time} left', { time: formatDuration(data.remaining_secs) })}</Chip>
          )}
          <Toggle
            label={t('Guest hotspot')}
            checked={data.enabled}
            disabled={busy || (!data.enabled && !valid)}
            onChange={(on) =>
              apply(
                on
                  ? { ...settings, enabled: true }
                  : { enabled: false },
                on ? t('Guest Wi-Fi enabled') : t('Guest Wi-Fi disabled'),
              )
            }
          />
        </div>
      }
    >
      <div className="space-y-3 text-[13px]">
        <p className="text-xs leading-5 text-ink2">
          {t('Password required. Isolation filters LAN and admin traffic. Speed caps follow active clients and may not cover accelerated traffic.')}
        </p>

        <div className="grid gap-3 sm:grid-cols-2">
          <Field label={t('Guest SSID')}>
            <Input value={ssid} disabled={busy} maxLength={32} onChange={(e) => setSsidDraft(e.target.value)} />
          </Field>
          <Field
            label={t('Guest password')}
            hint={data.has_password ? t('Leave unchanged to keep the current password') : t('8–63 printable ASCII characters')}
          >
            <Input
              type="password"
              autoComplete="new-password"
              value={password}
              disabled={busy}
              maxLength={63}
              placeholder={data.has_password ? '••••••••' : t('Guest password')}
              onChange={(e) => setPassword(e.target.value)}
            />
          </Field>
          <Field label={t('Bandwidth limit')}>
            <Select disabled={busy} value={limitMbps} onChange={(e) => setLimitDraft(Number(e.target.value))}>
              <option value={0}>{t('Unlimited')}</option>
              {[5, 10, 20, 50, 100, 200].map((v) => (
                <option key={v} value={v}>{v} Mbps</option>
              ))}
            </Select>
          </Field>
          <Field label={t('Auto-disable timer')}>
            <Select disabled={busy} value={durationMins} onChange={(e) => setDurationDraft(Number(e.target.value))}>
              <option value={0}>{t('No timer')}</option>
              <option value={30}>{t('{n} minutes', { n: 30 })}</option>
              <option value={60}>{t('1 hour')}</option>
              <option value={120}>{t('2 hours')}</option>
              <option value={240}>{t('4 hours')}</option>
              <option value={480}>{t('8 hours')}</option>
            </Select>
          </Field>
        </div>

        <div className="flex flex-wrap items-center gap-5 border-t border-line/8 pt-3 text-xs">
          <label className="flex items-center gap-2">
            <Toggle label={t('Block LAN & router admin')} checked={isolate} disabled={busy} onChange={setIsolateDraft} />
            <span className="text-ink">{t('Block LAN & router admin')}</span>
          </label>
          <label className="flex items-center gap-2">
            <Toggle label="2.4 GHz" checked={band2g} disabled={busy} onChange={setBand2gDraft} />
            <span className="text-ink">2.4 GHz</span>
          </label>
          <label className="flex items-center gap-2">
            <Toggle label="5 GHz" checked={band5g} disabled={busy} onChange={setBand5gDraft} />
            <span className="text-ink">5 GHz</span>
          </label>
        </div>

        <div className="flex flex-wrap items-center gap-2">
          <Button
            variant="primary"
            loading={busy}
            disabled={!valid}
            onClick={() => void apply({ ...settings, enabled: data.enabled }, t('Guest Wi-Fi saved'))}
          >
            {t('Save guest Wi-Fi')}
          </Button>
          {data.enabled && (
            <span className="ml-auto text-xs text-ink3">
              {data.clients !== 1 ? t('{n} clients', { n: data.clients }) : t('{n} client', { n: data.clients })}
            </span>
          )}
        </div>

        {data.enabled && !busy && (data.broadcasting ? <GuestQr key={data.ssid} ssid={data.ssid} /> : <Chip tone="warn">{t('Not broadcasting')}</Chip>)}
      </div>
    </Card>
  )
}
