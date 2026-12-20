import { useState } from 'react'
import { api } from '../../data/api'
import { get, post } from '../../data/client'
import { usePoll } from '../../data/poll'
import { t } from '../../i18n'
import type { CellBookmark } from '../../types'
import { Button, Input } from '../../ui/controls'
import { toast, toastError } from '../../ui/feedback'
import { Card, Chip } from '../../ui/primitives'

interface ParsedNeighbor {
  tech: 'nr' | 'lte'
  pci: number
  arfcn: number
  band: string
  rsrp?: number
}

// Parse common ZTE neighbor formats: "earfcn,pci,rsrp,rsrq" or "band,arfcn,pci,rsrp"
function parseNeighbors(raw: Record<string, unknown> | undefined): ParsedNeighbor[] {
  if (!raw) return []
  const out: ParsedNeighbor[] = []
  const seen = new Set<string>()
  for (const [k, v] of Object.entries(raw)) {
    if (typeof v !== 'string' || !v.trim()) continue
    const tech: 'nr' | 'lte' = k.toUpperCase().includes('NR') ? 'nr' : 'lte'
    for (const row of v.split(';')) {
      const nums = row
        .split(',')
        .map((s) => Number(s.trim()))
        .filter((n) => Number.isFinite(n))
      if (nums.length < 2) continue
      // Heuristic: ARFCN is > 1007 (NR) or > 503 (LTE), PCI is 0..1007 (NR) / 0..503 (LTE), RSRP is -150..-30.
      const maxPci = tech === 'nr' ? 1007 : 503
      const arfcn = nums.find((n) => Number.isInteger(n) && n > maxPci && n < 3_300_000)
      const pci = nums.find((n) => Number.isInteger(n) && n >= 0 && n <= maxPci && n !== arfcn)
      const rsrp = nums.find((n) => n >= -150 && n <= -30)
      if (arfcn == null || pci == null) continue
      const key = `${tech}:${pci}:${arfcn}`
      if (seen.has(key)) continue
      seen.add(key)
      out.push({ tech, pci, arfcn, band: '', rsrp: rsrp != null ? Math.round(rsrp) : undefined })
    }
  }
  return out
}

export default function CellBookmarksCard({
  onLock,
}: {
  onLock: (tech: 'nr' | 'lte', pci: number, arfcn: number, band?: string) => void
}) {
  const { data: bookmarks, mutate } = usePoll<CellBookmark[]>('cell-bookmarks', api.cellBookmarksGet, 30000)
  const [neighbors, setNeighbors] = useState<ParsedNeighbor[]>([])
  const [scanning, setScanning] = useState(false)
  const [busy, setBusy] = useState(false)
  const [draftName, setDraftName] = useState('')
  const [draftBand, setDraftBand] = useState('')
  const [savingCell, setSavingCell] = useState<ParsedNeighbor | null>(null)

  async function scanNeighbors() {
    setScanning(true)
    try {
      const res = await post('/api/monitor/action', { target: 'scan', on: true })
      const parsed = parseNeighbors(res.neighbors as Record<string, unknown> | undefined)
      if (!parsed.length) {
        const mon = await get('/api/monitor')
        setNeighbors(parseNeighbors(mon.neighbors as Record<string, unknown> | undefined))
      } else {
        setNeighbors(parsed)
      }
      toast(t('Neighbor scan completed'), 'ok')
    } catch (e) {
      toastError(e, t('Request failed'))
    } finally {
      setScanning(false)
    }
  }

  async function remove(id: number) {
    setBusy(true)
    try {
      mutate(await api.cellBookmarkDelete(id))
      toast(t('Bookmark removed'))
    } catch (e) {
      toastError(e, t('Delete failed'))
    } finally {
      setBusy(false)
    }
  }

  async function saveNeighborBookmark() {
    if (!savingCell || !draftName.trim()) return
    setBusy(true)
    try {
      mutate(
        await api.cellBookmarkAdd({
          name: draftName.trim(),
          tech: savingCell.tech,
          band: draftBand.trim() || savingCell.band,
          pci: savingCell.pci,
          arfcn: savingCell.arfcn,
          rsrp: savingCell.rsrp,
        }),
      )
      setSavingCell(null)
      setDraftName('')
      setDraftBand('')
      toast(t('Cell bookmark saved'), 'ok')
    } catch (e) {
      toastError(e, t('Save failed'))
    } finally {
      setBusy(false)
    }
  }

  return (
    <Card
      title={t('Cell bookmarks & neighbor quick-lock')}
      action={
        <Button size="sm" variant="outline" loading={scanning} onClick={scanNeighbors}>
          {t('Scan neighbors')}
        </Button>
      }
    >
      <div className="space-y-4 text-[13px]">
        <p className="text-xs text-ink2">
          {t('Save good serving or neighbor cells with a label so you can lock back to them in one click without typing PCI or ARFCN.')}
        </p>

        {bookmarks && bookmarks.length > 0 ? (
          <div className="divide-y divide-line/8 rounded-xl border border-line/10 px-3">
            {bookmarks.map((b) => {
              const bandNum = b.band.replace(/\D/g, '')
              return (
                <div key={b.id} className="flex flex-wrap items-center justify-between gap-2 py-2.5">
                  <div className="min-w-0">
                    <div className="flex flex-wrap items-center gap-1.5">
                      <Chip tone={b.tech === 'nr' ? 'nr' : 'lte'}>{b.tech.toUpperCase()}</Chip>
                      <span className="font-semibold text-ink">{b.name}</span>
                      {b.band && <span className="text-xs font-medium text-accent">{b.band}</span>}
                    </div>
                    <p className="tnum mt-0.5 font-mono text-[11px] text-ink3">
                      PCI {b.pci} · ARFCN {b.arfcn}
                      {b.rsrp != null ? ` · ${b.rsrp} dBm` : ''}
                      {b.note ? ` · ${b.note}` : ''}
                    </p>
                  </div>
                  <div className="flex items-center gap-1.5">
                    <Button
                      size="sm"
                      variant="outline"
                      disabled={busy}
                      onClick={() => onLock(b.tech, b.pci, b.arfcn, b.tech === 'nr' ? bandNum || undefined : undefined)}
                    >
                      {t('Lock')}
                    </Button>
                    <Button size="sm" variant="ghost" disabled={busy} onClick={() => remove(b.id)}>
                      {t('Delete')}
                    </Button>
                  </div>
                </div>
              )
            })}
          </div>
        ) : (
          <p className="text-xs text-ink3">{t('No saved cell bookmarks yet. Save any serving cell above or scan neighbors.')}</p>
        )}

        {neighbors.length > 0 && (
          <div className="space-y-2 border-t border-line/10 pt-3">
            <p className="text-xs font-semibold text-ink2">{t('Detected neighbors')}</p>
            <div className="divide-y divide-line/8 rounded-xl bg-surface2/50 px-3">
              {neighbors.map((n, i) => (
                <div key={i} className="flex flex-wrap items-center justify-between gap-2 py-2">
                  <div className="tnum flex flex-wrap items-center gap-2 font-mono text-xs">
                    <Chip tone={n.tech === 'nr' ? 'nr' : 'lte'}>{n.tech.toUpperCase()}</Chip>
                    <span>PCI {n.pci}</span>
                    <span>ARFCN {n.arfcn}</span>
                    {n.rsrp != null && <span className="text-ink2">{n.rsrp} dBm</span>}
                  </div>
                  <div className="flex gap-1.5">
                    <Button size="sm" variant="outline" onClick={() => onLock(n.tech, n.pci, n.arfcn)}>
                      {t('Lock')}
                    </Button>
                    <Button
                      size="sm"
                      variant="ghost"
                      onClick={() => {
                        setSavingCell(n)
                        setDraftName(`${n.tech.toUpperCase()} PCI ${n.pci}`)
                        setDraftBand(n.band)
                      }}
                    >
                      {t('Save')}
                    </Button>
                  </div>
                </div>
              ))}
            </div>
          </div>
        )}

        {savingCell && (
          <div className="flex flex-wrap items-end gap-2 rounded-xl border border-accent/25 bg-accent/5 p-3">
            <div className="min-w-[140px] flex-1">
              <p className="mb-1 text-[11px] font-semibold text-ink2">{t('Bookmark name')}</p>
              <Input value={draftName} maxLength={40} onChange={(e) => setDraftName(e.target.value)} />
            </div>
            {savingCell.tech === 'nr' && (
              <div className="w-24">
                <p className="mb-1 text-[11px] font-semibold text-ink2">{t('Band')}</p>
                <Input value={draftBand} maxLength={8} placeholder="n78" onChange={(e) => setDraftBand(e.target.value)} />
              </div>
            )}
            <Button size="sm" variant="primary" loading={busy} onClick={saveNeighborBookmark}>
              {t('Save')}
            </Button>
            <Button size="sm" variant="ghost" onClick={() => setSavingCell(null)}>
              {t('Cancel')}
            </Button>
          </div>
        )}
      </div>
    </Card>
  )
}
