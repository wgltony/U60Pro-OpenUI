import type { UplinkSecurity, WifiBand } from '../../types'

export function joinCode(band: WifiBand): string | null {
  if (!band.enabled || band.active === false || !band.ssid) return null
  const security = (band.security ?? '').toLowerCase().split('+')[0]
  const type = ['none', 'open'].includes(security) ? 'nopass'
    : ['sae', 'psk3'].includes(security) ? 'SAE'
    : ['psk', 'psk2', 'psk-mixed', 'mixed-psk', 'sae-mixed', 'psk3-mixed'].includes(security) ? 'WPA' : null
  if (!type || (type !== 'nopass' && (!band.password || band.password === '••••••••'))) return null
  const esc = (v: string) => v.replace(/([\\;,:"])/g, '\\$1')
  return `WIFI:T:${type};S:${esc(band.ssid)};${type === 'nopass' ? '' : `P:${esc(band.password ?? '')};`}${band.hidden ? 'H:true;' : ''};`
}

/** Parse only Wi-Fi credentials. Never navigate to an encoded URL or initiate a connection. */
export function parseWifiCode(raw: string) {
  if (!raw.startsWith('WIFI:') || raw.length > 1024 || !raw.endsWith(';')) return null
  const fields = new Map<string, string>()
  let item = ''
  for (let i = 5; i < raw.length; i++) {
    const ch = raw[i]
    if (ch === '\\') {
      const next = raw[++i]
      if (!next || !'\\;,:"'.includes(next)) return null
      item += next
    } else if (ch === ';') {
      if (!item) continue
      const sep = item.indexOf(':')
      const key = item.slice(0, sep)
      if (sep < 1 || fields.has(key) || !['T', 'S', 'P', 'H'].includes(key)) return null
      fields.set(key, item.slice(sep + 1))
      item = ''
    } else item += ch
  }
  const ssid = fields.get('S') ?? ''
  const password = fields.get('P') ?? ''
  const auth = fields.get('T')?.toUpperCase()
  const security: UplinkSecurity | null = auth === 'NOPASS' ? 'open' : auth === 'WPA' ? 'wpa2_wpa3'
    : auth === 'WPA2' ? 'wpa2' : auth === 'SAE' || auth === 'WPA3' ? 'wpa3' : null
  const hidden = (fields.get('H') ?? 'false').toLowerCase()
  if (item || !ssid || !security || (security === 'open') !== !password || !['false', 'true', '1', '0'].includes(hidden)) return null
  return { ssid, password, security, hidden: hidden === 'true' || hidden === '1' }
}
