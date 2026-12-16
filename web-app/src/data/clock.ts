// The router's time and the browser's local time can be in different countries.
// Never parse the panel's civil date as a browser-local Date or apply DST twice.
export type ZoneMode = 'auto' | 'region' | 'fixed'
export type ZoneConfig = { revision: number; mode: ZoneMode; zone?: string | null; offset?: number }
export type ClockReport = {
  config: ZoneConfig & { source: 'network' | 'ip' | 'carrier' | 'legacy' | 'manual' | 'unknown' }
  location: { uplink: 'relay' | 'mobile' | null; carrier: number | null; ip_zone: string | null; checking: boolean; pending: boolean; conflict: boolean; save_failed: boolean }
  state: 'verified' | 'waiting' | 'holdover' | 'skew'
  utc: number | null; offset: number | null; skew: number | null; age: number | null
  corrections: number; last_delta: number | null
}
const two = (n: number) => String(n).padStart(2, '0')
export function offsetText(minutes?: number | null) {
  if (minutes == null) return '—'
  const m = Math.abs(minutes)
  return `UTC${minutes < 0 ? '−' : '+'}${two(Math.floor(m / 60))}:${two(m % 60)}`
}
export function civilTime(epoch?: number | null, minutes?: number | null) {
  if (!epoch || minutes == null) return { date: '—', time: '--:--' }
  const iso = new Date((epoch + minutes * 60) * 1000).toISOString()
  return { date: iso.slice(0, 10), time: iso.slice(11, 16) }
}
export function browserZone() {
  const zone = Intl.DateTimeFormat().resolvedOptions().timeZone
  return zone?.includes('/') ? zone : 'UTC'
}
export function regions(...extra: (string | null | undefined)[]) {
  const supported = Intl.supportedValuesOf?.('timeZone') ?? []
  return Array.from(new Set([browserZone(), ...extra.filter((z): z is string => !!z), 'UTC', 'Asia/Shanghai', 'Asia/Hong_Kong', 'Asia/Taipei', 'Asia/Tokyo', 'Asia/Singapore', 'Europe/London', 'Europe/Paris', 'America/New_York', 'America/Chicago', 'America/Denver', 'America/Los_Angeles', 'Pacific/Auckland', 'Australia/Sydney', ...supported]))
}
export function zoneEdit(revision: number, mode: ZoneMode, zone: string, offset: number): ZoneConfig {
  if (mode === 'auto') return { revision, mode }
  return mode === 'region' ? { revision, mode, zone: zone.trim() } : { revision, mode, offset }
}
