import { useState } from 'react'
import { get, put } from '../../data/client'
import { usePoll } from '../../data/poll'
import { t } from '../../i18n'
import { Card } from '../../ui/primitives'
import { Button, Input } from '../../ui/controls'
import { confirm, toast, toastError } from '../../ui/feedback'

const url = '/api/screen/lock'
const read = async () => (await get(url)).enabled === true
export default function ScreenLock() {
  const { data, mutate } = usePoll('panel-lock', read, 15000)
  const [pin, set] = useState('')
  const [repeat, again] = useState('')
  const [busy, wait] = useState(false)
  async function save(value: string) {
    if (busy || !await confirm({ title: value ? t('Lock DevUI now and after sleep?') : t('Remove screen PIN?'), confirmLabel: t('Apply') })) return
    wait(true)
    try {
      mutate((await put(url, { pin: value })).enabled === true)
      set(''); again(''); toast(t('Saved'), 'ok')
    } catch (e) { toastError(e, t('Save failed')) } finally { wait(false) }
  }
  if (data == null) return null
  return <Card title={t('Screen PIN')} action={<span className="text-xs text-ink2">{data ? t('On') : t('Off')}</span>}>
    <p className="mb-3 text-xs leading-5 text-ink2">{t('DevUI only. Does not lock the stock UI or power menu. Set a separate six-digit code on a trusted network. Reset it here if forgotten.')}</p>
    <div className="grid gap-3 sm:grid-cols-2">
      <Input type="password" autoComplete="new-password" inputMode="numeric" maxLength={6} placeholder={t('New screen PIN')} value={pin} onChange={e => set(e.target.value.replace(/\D/g, ''))} />
      <Input type="password" autoComplete="new-password" inputMode="numeric" maxLength={6} placeholder={t('Repeat screen PIN')} value={repeat} onChange={e => again(e.target.value.replace(/\D/g, ''))} />
    </div>
    <div className="mt-3 flex gap-2"><Button disabled={busy || pin.length !== 6 || pin !== repeat} onClick={() => save(pin)}>{t('Set screen PIN')}</Button>
      {data && <Button disabled={busy} variant="subtle" onClick={() => save('')}>{t('Remove PIN')}</Button>}
    </div>
  </Card>
}
