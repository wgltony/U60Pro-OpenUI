export const feeds = {
  Light: 'light', Normal: 'multi', Pro: 'pro', 'Pro++': 'pro.plus', Ultimate: 'ultimate',
} as const
export type Tier = keyof typeof feeds
export const tiers = Object.keys(feeds) as Tier[]
export const maxBytes = 10 * 1024 * 1024

export function source(tier: Tier) {
  return `https://raw.githubusercontent.com/hagezi/dns-blocklists/main/wildcard/${feeds[tier]}-onlydomains.txt`
}

// The agent checks both the requested tier and the previous selection under
// its writer lock. Only the unmodified file following this line is persisted.
export function payload(file: Blob, tier: Tier, previous: Tier | null, version: string, revision: number) {
  return new Blob([JSON.stringify({ tier, previous, version, revision }), '\n', file])
}
