import { useState } from 'react'
import { upload } from '../../data/client'
import { N_, t } from '../../i18n'
import { Button } from '../../ui/controls'
import { toast, toastError } from '../../ui/feedback'
import { Card } from '../../ui/primitives'

const images = import.meta.glob('./walls/*.webp', { query: '?url', eager: true, import: 'default' }) as Record<string, string>
const titles = [N_('Earth glow'), N_('Blue horizon'), N_('Copper moon'), N_('Aurora'), N_('Iris'), N_('Blue ridges'), N_('Dusk'), N_('Sound waves')]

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
    for (let i = 0; i < data.length; i += 4) {
      pixels.setUint16(i / 2, ((data[i] & 248) << 8) | ((data[i + 1] & 252) << 3) | (data[i + 2] >> 3), true)
    }
    return { preview: canvas.toDataURL(), blob: new Blob([pixels.buffer]) }
  } finally { URL.revokeObjectURL(url) }
}
export default function Wallpaper() {
  const [pick, select] = useState(0)
  const [custom, setCustom] = useState<Awaited<ReturnType<typeof crop>>>()
  const [busy, setBusy] = useState(false)
  async function apply(target: 'home' | 'wake') {
    setBusy(true)
    try {
      const selected = pick < 0 ? custom!.blob : pick === 0 ? new Blob([new Uint8Array([0])]) : (await crop(await (await fetch(images[`./walls/${pick}.webp`])).blob(), false)).blob
      const endpoints = { home: '/api/screen/wall/home', wake: '/api/screen/wall/wake' }
      await upload(endpoints[target], selected, undefined, 15000)
      toast(target === 'home' ? t('Home wallpaper saved') : t('Wake wallpaper saved'), 'ok')
    } catch (e) { toastError(e, t('Wallpaper failed')) } finally { setBusy(false) }
  }
  return <Card title={t('Screen wallpapers')}>
    <div className="grid grid-cols-4 gap-2 md:grid-cols-8">
      {titles.map((name, i) => <button key={i} disabled={busy} aria-pressed={pick === i} onClick={() => select(i)} className="space-y-2 text-xs text-ink2">
        <img src={images[`./walls/${i}.webp`]} alt="" className={`aspect-[2/3] w-full rounded-xl ${pick === i ? 'ring-2 ring-accent ring-offset-2 ring-offset-surface' : ''}`} />
        <span className="block truncate">{t(name)}</span>
      </button>)}
    </div>
    <p className="my-3 text-xs leading-5 text-ink2">{t('Choose Earth glow to reset. Midnight and classic mode hide wallpapers. Local photos are centered, cropped and dimmed before upload.')}</p>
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
      {pick === -1 && <img className="w-14 rounded-lg" src={custom?.preview} alt={t('Preview photo')} />}
      <Button disabled={busy} onClick={() => apply('home')}>{t('Set home')}</Button><Button disabled={busy} onClick={() => apply('wake')}>{t('Set wake screen')}</Button>
    </div>
  </Card>
}
