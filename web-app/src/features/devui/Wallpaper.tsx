import { useEffect, useState } from 'react'
import { api } from '../../data/api'
import { upload } from '../../data/client'
import { N_, t } from '../../i18n'
import { Button } from '../../ui/controls'
import { toast, toastError } from '../../ui/feedback'
import { Card, Chip } from '../../ui/primitives'

const images = import.meta.glob('./walls/*.webp', { query: '?url', eager: true, import: 'default' }) as Record<string, string>
const titles = [N_('Earth glow'), N_('Blue horizon'), N_('Copper moon'), N_('Aurora'), N_('Iris'), N_('Blue ridges'), N_('Dusk'), N_('Sound waves')]

// 4x4 Bayer ordered dithering matrix: removes dark-gradient banding on the 16-bit RGB565 panel.
const BAYER4 = [
  0, 8, 2, 10,
  12, 4, 14, 6,
  3, 11, 1, 9,
  15, 7, 13, 5,
]

function clampByte(v: number) {
  return v < 0 ? 0 : v > 255 ? 255 : v
}

// The modem never sees an image decoder, the original file or its metadata.
async function crop(file: Blob, custom: boolean) {
  const image = new Image()
  const url = URL.createObjectURL(file)
  try {
    image.src = url
    await image.decode()
    const canvas = document.createElement('canvas')
    canvas.width = 320; canvas.height = 480
    const ctx = canvas.getContext('2d')!
    const scale = Math.max(320 / image.width, 480 / image.height)
    const w = image.width * scale, h = image.height * scale
    ctx.drawImage(image, (320 - w) / 2, (480 - h) / 2, w, h)
    if (custom) {
      ctx.fillStyle = '#0005127a'
      ctx.fillRect(0, 0, 320, 480)
    }
    const data = ctx.getImageData(0, 0, 320, 480).data
    const pixels = new DataView(new ArrayBuffer(320 * 480 * 2))
    for (let y = 0; y < 480; y++) {
      const row = (y & 3) * 4
      for (let x = 0; x < 320; x++) {
        const idx = (y * 320 + x) * 4
        const d = (BAYER4[row + (x & 3)] + 0.5) / 16 - 0.5
        const r = clampByte(Math.round(data[idx] + d * 8))
        const g = clampByte(Math.round(data[idx + 1] + d * 4))
        const b = clampByte(Math.round(data[idx + 2] + d * 8))
        pixels.setUint16((y * 320 + x) * 2, ((r & 248) << 8) | ((g & 252) << 3) | (b >> 3), true)
      }
    }
    return { preview: canvas.toDataURL(), blob: new Blob([pixels.buffer]) }
  } finally { URL.revokeObjectURL(url) }
}

export default function Wallpaper() {
  const [pick, select] = useState(0)
  const [custom, setCustom] = useState<Awaited<ReturnType<typeof crop>>>()
  const [wallState, setWallState] = useState<{ home: boolean; wake: boolean } | null>(null)
  const [busy, setBusy] = useState(false)

  useEffect(() => {
    let live = true
    api.wallStatus().then(s => { if (live) setWallState(s) }).catch(() => {})
    return () => { live = false }
  }, [])

  async function apply(target: 'home' | 'wake' | 'both') {
    setBusy(true)
    try {
      const selected = pick < 0 ? custom!.blob : pick === 0 ? new Blob([new Uint8Array([0])]) : (await crop(await (await fetch(images[`./walls/${pick}.webp`])).blob(), false)).blob
      const endpoints = { home: '/api/screen/wall/home', wake: '/api/screen/wall/wake' }
      const targets: ('home' | 'wake')[] = target === 'both' ? ['home', 'wake'] : [target]
      for (const slot of targets) await upload(endpoints[slot], selected, undefined, 15000)
      const isCustom = pick !== 0
      setWallState(prev => ({
        home: targets.includes('home') ? isCustom : (prev?.home ?? false),
        wake: targets.includes('wake') ? isCustom : (prev?.wake ?? false),
      }))
      api.wallStatus().then(setWallState).catch(() => {})
      toast(target === 'both' ? t('Home and wake wallpapers saved') : target === 'home' ? t('Home wallpaper saved') : t('Wake wallpaper saved'), 'ok')
    } catch (e) { toastError(e, t('Wallpaper failed')) } finally { setBusy(false) }
  }

  const previewSrc = pick < 0 ? custom?.preview : images[`./walls/${pick}.webp`]

  return <Card
    title={t('Screen wallpapers')}
    action={wallState && (
      <div className="flex flex-wrap items-center gap-1.5">
        <Chip tone={wallState.home ? 'accent' : 'default'}>{t('Home: {state}', { state: wallState.home ? t('Custom') : t('Default') })}</Chip>
        <Chip tone={wallState.wake ? 'accent' : 'default'}>{t('Wake: {state}', { state: wallState.wake ? t('Custom') : t('Default') })}</Chip>
      </div>
    )}
  >
    <div className="grid grid-cols-4 gap-2 md:grid-cols-8">
      {titles.map((name, i) => <button key={i} disabled={busy} aria-pressed={pick === i} onClick={() => select(i)} className="space-y-2 text-xs text-ink2">
        <img src={images[`./walls/${i}.webp`]} alt="" className={`aspect-[2/3] w-full rounded-xl ${pick === i ? 'ring-2 ring-accent ring-offset-2 ring-offset-surface' : ''}`} />
        <span className="block truncate">{t(name)}</span>
      </button>)}
    </div>
    <p className="my-3 text-xs leading-5 text-ink2">{t('Choose Earth glow to reset. Midnight and classic mode hide wallpapers. Local photos are centered, cropped and dimmed before upload.')}</p>
    <div className="flex flex-wrap items-center gap-4">
      {previewSrc && (
        <div className="relative aspect-[2/3] w-24 shrink-0 overflow-hidden rounded-xl border border-line/15 bg-black shadow-sm" aria-label={t('Screen safe-zone preview')}>
          <img className="h-full w-full object-cover" src={previewSrc} alt={t('Preview photo')} />
          <div className="pointer-events-none absolute inset-0 flex flex-col justify-between bg-gradient-to-b from-black/45 via-transparent to-black/55 p-1.5">
            <div className="flex items-center justify-between text-[8px] font-semibold text-white/85">
              <span className="tnum">09:41</span>
              <span className="h-1.5 w-3 rounded-[2px] border border-white/70" />
            </div>
            <div className="space-y-1">
              <div className="h-5 rounded-md border border-white/25 bg-black/45" />
              <div className="grid grid-cols-2 gap-1">
                <div className="h-6 rounded-md border border-white/25 bg-black/45" />
                <div className="h-6 rounded-md border border-white/25 bg-black/45" />
              </div>
            </div>
            <div className="mx-auto h-1.5 w-8 rounded-full bg-white/60" />
          </div>
        </div>
      )}
      <div className="min-w-0 flex-1 space-y-2.5">
        <p className="text-xs text-ink3">{t('Overlay guides show where the clock and status cards sit on the 320×480 screen.')}</p>
        <div className="flex flex-wrap items-center gap-2">
          <label className="cursor-pointer rounded-lg bg-surface2 px-3 py-2 text-sm">{t('Choose photo')}<input className="sr-only" disabled={busy} type="file" accept="image/jpeg,image/png,image/webp" onChange={async e => {
            const file = e.target.files?.[0]; e.target.value = ''
            if (!file) return
            setBusy(true)
            try {
              if (file.size > 12 * 1024 * 1024 || !['image/jpeg', 'image/png', 'image/webp'].includes(file.type)) throw new Error(t('Select a PNG, JPG or WebP up to 12 MB'))
              setCustom(await crop(file, true)); select(-1)
            } catch (e) { toastError(e, t('Wallpaper failed')) } finally { setBusy(false) }
          }} /></label>
          <Button disabled={busy} onClick={() => apply('home')}>{t('Set home')}</Button>
          <Button disabled={busy} onClick={() => apply('wake')}>{t('Set wake screen')}</Button>
          <Button variant="primary" disabled={busy} onClick={() => apply('both')}>{t('Set both')}</Button>
        </div>
      </div>
    </div>
  </Card>
}
