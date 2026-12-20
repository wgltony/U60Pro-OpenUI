import { formatBytes, formatSpeed, modemMode } from '../../format'
import { serviceLabel } from '../../data/cellular'
import { t } from '../../i18n'
import { IArrowDown, IArrowUp } from '../../icons'
import type { ActiveTraffic, HomeData } from '../../types'
import './orbit.css'

// "740.4 Mbps" → the figure, then a smaller, quieter unit (as on the device screen).
function Fig({ value, className = '' }: { value: string; className?: string }) {
  const i = value.lastIndexOf(' ')
  if (i < 1 || !/\d/.test(value[i - 1])) return <span className={className}>{value}</span>
  return <span className={className}>{value.slice(0, i)}<span className="orbit-unit">{value.slice(i + 1)}</span></span>
}

// The hero names the radio the way people do: ENDC is 5G NSA.
function radioName(type?: string): [string, string] {
  const mode = modemMode(type)
  if (mode === 'ENDC') return ['5G', 'NSA']
  if (mode === 'SA') return ['5G', 'SA']
  if (mode === 'LTE') return ['4G', 'LTE']
  return [mode, '']
}

function Plot({ points }: { points: ActiveTraffic['history'] }) {
  if (points.length < 2) return <div className="grid h-20 place-items-center text-xs text-blue-100/70">{t('Waiting for speed samples')}</div>
  const peak = Math.max(50, ...points.flat())
  const x = (i: number) => (60 - points.length + i) * 10
  const y = (v: number) => 76 - 70 * v / peak
  const line = (k: number) => points.map((pair, i) => `${x(i)},${y(pair[k])}`).join(' ')
  const last = points.at(-1)
  return <div className="relative h-20 w-full">
    <svg className="h-full w-full overflow-visible" viewBox="0 0 590 80" preserveAspectRatio="none" role="img" aria-label={t('Throughput')}>
      <defs><linearGradient id="rx-fill" x2="0" y2="1"><stop stopColor="#52a6ff" stopOpacity=".5"/><stop offset="1" stopColor="#52a6ff" stopOpacity=".02"/></linearGradient></defs>
      {[6, 41, 76].map(g => <path key={g} d={`M0 ${g} H590`} stroke="#cadcff" strokeOpacity=".15" strokeDasharray="4 6" vectorEffect="non-scaling-stroke"/>)}
      <polygon fill="url(#rx-fill)" points={`${x(0)},76 ${line(0)} 590,76`}/>
      {['#72baff', '#ffb369'].map((stroke, k) => <polyline key={stroke} fill="none" stroke={stroke} strokeWidth="2.4" vectorEffect="non-scaling-stroke" strokeLinejoin="round" strokeLinecap="round" points={line(k)}/>)}
    </svg>
    {last?.map((v, i) => (
      <span
        key={i}
        aria-hidden="true"
        className="orbit-end pointer-events-none absolute right-0 h-[7px] w-[7px] translate-x-1/2 -translate-y-1/2 rounded-full"
        style={{ top: `${(y(v) / 80) * 100}%`, backgroundColor: i ? '#ffc282' : '#99daff' }}
      />
    ))}
  </div>
}

export default function Orbit({ data, error, onSettings, onApn }: { data: HomeData; error: boolean; onSettings?: () => void; onApn?: () => void }) {
  const { active_traffic: live, signal, budget_gb: gb = 0 } = data
  const relay = live?.source === 'r' || live?.source === 'g'
  const service = !error && !data.sources?.signal?.stale ? serviceLabel(signal) : ''
  const offline = !!service && signal?.service !== 'online'
  const [mode, variant] = relay ? ['Wi-Fi', ''] : !signal?.type && offline ? ['SIM', ''] : radioName(signal?.type)
  const noSession = (offline && !relay) || live?.source === '-'
  const caption = error || live?.source === '-' ? t('Not available') : noSession ? t('Mobile network') : !live ? t('Cellular counters only')
    : live.source === 'g' ? t('Relay sign-in') : relay ? t('Wi-Fi relay') : live.fallback_secs != null ? t('Back on mobile') : t('Mobile network')
  const used = live?.cycle_bytes
  const pct = gb && used != null ? used / (gb * 1e7) : null
  const warn = pct != null && pct >= 80
  const rate = (kbps?: number | null, legacy?: number) => {
    const speed = live ? kbps == null ? null : kbps * 125 : legacy
    return error || noSession || speed == null ? '—' : formatSpeed(speed)
  }
  const history = error || noSession ? [] : live?.history?.slice(-60) ?? []
  return <section className="orbit-hero tnum" aria-label={t('Throughput')}>
    <div className="orbit-metrics">
      <div className="orbit-caption"><span className={`h-1.5 w-1.5 rounded-full ${error || live?.source === '-' ? 'bg-slate-400' : live?.fallback_secs != null || live?.source === 'g' ? 'bg-amber-300' : 'bg-blue-300'}`}/>{caption}</div>
      <p className="orbit-mode">{mode}{variant && <span>{variant}</span>}</p>
      {service && <button className={`orbit-service${offline ? ' orbit-warn' : ''}`} onClick={onApn} disabled={!onApn}>
        {service} <span>{t('APN details')} ›</span>
      </button>}
      {live?.fallback_secs != null && <p className="text-xs text-amber-200">{t('Mobile since fallback')}: {live.fallback_bytes == null ? '—' : formatBytes(live.fallback_bytes)}</p>}
      {live && <button className="orbit-budget" onClick={onSettings} disabled={!onSettings}>
        <span className="orbit-stat">{t('Mobile today')}<Fig value={live.today_bytes == null ? '—' : formatBytes(live.today_bytes)}/></span>
        <span className={`orbit-stat ${warn ? 'orbit-warn' : ''}`}>
          <span>{t('This cycle')}{pct != null && ` · ${Math.min(999, Math.round(pct))}%`}{onSettings && <span aria-hidden="true"> ›</span>}</span>
          <span><Fig value={used == null ? '—' : formatBytes(used)}/>{gb > 0 && <span className="orbit-unit">/ {gb} GB</span>}</span>
        </span>
        {pct != null && <span className="orbit-meter"><span className={warn ? 'bg-amber-300' : 'bg-blue-300'} style={{ width: `${Math.min(100, pct)}%` }}/></span>}
      </button>}
    </div>
    <div className="orbit-rates">
      <div className="mb-3 grid grid-cols-2 gap-2">
        <div className="orbit-rate text-[#92caff]"><span><IArrowDown size={13} strokeWidth={2.2}/>{t('Download')}</span><Fig value={rate(live?.down_kbps, data.speed?.rx_bps)}/></div>
        <div className="orbit-rate items-end text-[#ffca92]"><span><IArrowUp size={13} strokeWidth={2.2}/>{t('Upload')}</span><Fig value={rate(live?.up_kbps, data.speed?.tx_bps)}/></div>
      </div>
      {live && !noSession && <Plot points={history}/>}
      {!noSession && <div className="mt-1.5 flex justify-between text-[11px] text-blue-100/70"><span>{live ? '−120 s' : ''}</span>
        {history.length > 0 || !live ? t('Peak {speed} down', { speed: live ? formatSpeed(Math.max(...history.map(p => p[0])) * 125) : data.speed ? formatSpeed(data.speed.max_rx_bps) : '—' }) : null}
      </div>}
    </div>
  </section>
}
