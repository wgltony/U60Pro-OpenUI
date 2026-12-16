import { useState } from 'react'
import { get, post, put } from '../../data/client'
import { usePoll } from '../../data/poll'
import { t } from '../../i18n'
import { Button, Input } from '../../ui/controls'
import { toast, toastError } from '../../ui/feedback'

const endpoint = '/api/sms/alerts'
const read = () => get(endpoint)
export function Alerts() {
  const { data, refresh } = usePoll('sms-alerts', read, 15000)
  const [key, setKey] = useState('')
  const [busy, setBusy] = useState(false)
  async function save(action: 'off' | 'on' | 'test') {
    setBusy(true)
    try {
      if (action === 'test') await post('/api/sms/alerts/test')
      else await put(endpoint, { key: action === 'off' ? '' : key.trim() })
      setKey('')
      refresh()
      toast(t('Done'))
    } catch (e) { toastError(e, t('Request failed')) } finally { setBusy(false) }
  }
  if (!data) return null
  return <details className="rounded-2xl border border-line/10 bg-surface p-4 text-sm text-ink">
    <summary className="cursor-pointer font-semibold">{t('SMS alerts · Bark')} {data.enabled ? (t('On')) : (t('Off'))} {data.last_ok === false && (t(' · Last push failed'))}</summary>
    <p className="my-3 text-xs leading-5 text-ink2">{t('When the count rises, send only the unread count to api.day.app. Never sends numbers, text or codes. Configure on a trusted network only.')}</p>
    <Input type="password" autoComplete="off" placeholder={t('Bark device key (not a URL)')} value={key} onChange={e => setKey(e.target.value)} />
    <div className="mt-3 flex flex-wrap gap-2"><Button disabled={busy || !/^[\w-]{8,128}$/.test(key.trim())} variant="primary" onClick={() => save('on')}>{t('Enable')}</Button>
      {!!data.enabled && <><Button disabled={busy} onClick={() => save('test')}>{t('Test push')}</Button><Button disabled={busy} onClick={() => save('off')}>{t('Disable & clear')}</Button></>}
    </div>
  </details>
}
