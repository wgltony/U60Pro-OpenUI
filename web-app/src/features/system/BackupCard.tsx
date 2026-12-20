import { useState } from 'react'
import { api } from '../../data/api'
import { t } from '../../i18n'
import { Button, Field, Input, Toggle } from '../../ui/controls'
import { confirm, toast, toastError } from '../../ui/feedback'
import { Card } from '../../ui/primitives'

export default function BackupCard() {
  const [exportPass, setExportPass] = useState('')
  const [includeSecrets, setIncludeSecrets] = useState(false)
  const [restorePass, setRestorePass] = useState('')
  const [bundleText, setBundleText] = useState('')
  const [fileName, setFileName] = useState('')
  const [restored, setRestored] = useState<string[]>([])
  const [busy, setBusy] = useState<'export' | 'restore' | null>(null)

  async function doExport() {
    setBusy('export')
    try {
      const res = await api.backupExport(exportPass, includeSecrets)
      const blob = new Blob([res.bundle + '\n'], { type: 'text/plain;charset=utf-8' })
      const url = URL.createObjectURL(blob)
      const a = document.createElement('a')
      const stamp = new Date().toISOString().slice(0, 10)
      a.href = url
      a.download = `u60pro-openui-${stamp}.backup`
      a.click()
      URL.revokeObjectURL(url)
      setExportPass('')
      toast(t('Encrypted backup exported ({n} files)', { n: res.files.length }), 'ok')
    } catch (e) {
      toastError(e, t('Backup export failed'))
    } finally {
      setBusy(null)
    }
  }

  async function doRestore() {
    const ok = await confirm({
      title: t('Restore configuration from backup?'),
      body: t('Matching OpenUI config files on the device will be overwritten. Agent password and screen PIN are never changed.'),
      confirmLabel: t('Restore'),
    })
    if (!ok) return
    setBusy('restore')
    try {
      const res = await api.backupRestore(restorePass, bundleText.trim())
      setRestored(res.restored)
      setRestorePass('')
      setBundleText('')
      setFileName('')
      toast(t('Restored {n} config files — restart agent to apply all changes', { n: res.restored.length }), 'ok')
    } catch (e) {
      toastError(e, t('Backup restore failed'))
    } finally {
      setBusy(null)
    }
  }

  return (
    <Card title={t('Encrypted configuration backup')}>
      <div className="space-y-4 text-[13px]">
        <p className="text-xs leading-5 text-ink2">
          {t('Export or restore OpenUI settings (DevUI, monitor, automation, charge policy, bookmarks, clock and optional proxy/alert configs) encrypted with ChaCha20 + HMAC-SHA256. Login password and screen PIN are never included.')}
        </p>

        <div className="grid gap-4 lg:grid-cols-2">
          <div className="space-y-3 rounded-xl bg-surface2/60 p-3">
            <p className="text-xs font-semibold text-ink">{t('Export backup')}</p>
            <Field label={t('Backup passphrase')} hint={t('At least 6 characters; required to restore')}>
              <Input
                type="password"
                autoComplete="new-password"
                value={exportPass}
                disabled={!!busy}
                onChange={(e) => setExportPass(e.target.value)}
                placeholder={t('Enter passphrase (6+ chars)')}
              />
            </Field>
            <div className="flex items-center justify-between gap-2 text-xs">
              <span className="text-ink2">{t('Include proxy, relay & alert credentials')}</span>
              <Toggle
                label={t('Include proxy, relay & alert credentials')}
                checked={includeSecrets}
                disabled={!!busy}
                onChange={setIncludeSecrets}
              />
            </div>
            <Button variant="primary" loading={busy === 'export'} disabled={!!busy || exportPass.length < 6} onClick={doExport}>
              {t('Download encrypted backup')}
            </Button>
          </div>

          <div className="space-y-3 rounded-xl bg-surface2/60 p-3">
            <p className="text-xs font-semibold text-ink">{t('Restore backup')}</p>
            <div className="flex flex-wrap items-center gap-2">
              <label className="cursor-pointer rounded-lg border border-line/15 bg-surface px-3 py-1.5 text-xs font-semibold text-ink hover:bg-surface2">
                {t('Choose backup file')}
                <input
                  className="sr-only"
                  type="file"
                  accept=".backup,.txt,text/plain"
                  disabled={!!busy}
                  onChange={async (e) => {
                    const f = e.target.files?.[0]
                    e.target.value = ''
                    if (!f) return
                    setFileName(f.name)
                    setBundleText(await f.text())
                  }}
                />
              </label>
              {fileName && <span className="truncate text-xs text-ink2">{fileName}</span>}
            </div>
            <Field label={t('Backup passphrase')}>
              <Input
                type="password"
                autoComplete="off"
                value={restorePass}
                disabled={!!busy}
                onChange={(e) => setRestorePass(e.target.value)}
                placeholder={t('Passphrase used during export')}
              />
            </Field>
            <Button
              variant="outline"
              loading={busy === 'restore'}
              disabled={!!busy || !bundleText.trim() || restorePass.length < 6}
              onClick={doRestore}
            >
              {t('Verify & restore')}
            </Button>
          </div>
        </div>

        {restored.length > 0 && (
          <p role="status" className="rounded-lg bg-ok/10 px-3 py-2 text-xs text-ok">
            {t('Restored: {files}. Restart agent below so every service reloads.', { files: restored.join(', ') })}
          </p>
        )}
      </div>
    </Card>
  )
}
