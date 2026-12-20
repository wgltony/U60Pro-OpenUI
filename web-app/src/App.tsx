import { Fragment, lazy, useEffect, useState } from 'react'
import { AUTH_EXPIRED_EVENT, clearToken, hasToken } from './data/client'
import { HomeProvider } from './app/HomeContext'
import Login from './app/Login'
import Shell, { type Group } from './app/Shell'
import { useTheme } from './app/theme'
import { ConfirmHost, Toaster } from './ui/feedback'
import { applyLang, getLang, type Lang } from './i18n'
import { api } from './data/api'

const Shield = lazy(() => import('./features/shield/Shield'))
const Plus = lazy(() => import('./features/plus/Plus'))
const SmsTab = lazy(() => import('./features/modem/SmsTab'))
const HomePage = lazy(() => import('./features/home/HomePage'))
const SignalGroup = lazy(() => import('./features/signal/SignalGroup'))
const NetworkGroup = lazy(() => import('./features/network/NetworkGroup'))
const UplinkPage = lazy(() => import('./features/network/UplinkPage'))
const ProxyPage = lazy(() => import('./features/proxy/ProxyPage'))
const DevUIPage = lazy(() => import('./features/devui/DevUIPage'))
const ModemGroup = lazy(() => import('./features/modem/ModemGroup'))
const SystemGroup = lazy(() => import('./features/system/SystemGroup'))

const GROUPS = new Set<Group>(['home', 'uplink', 'signal', 'network', 'proxy', 'modem', 'devui', 'system', 'sms', 'plus', 'shield'])
type SystemTab = 'metrics' | 'tools' | 'settings'

function parseHash(raw: string): { group: Group; systemTab?: SystemTab } {
  const hash = raw.replace(/^#/, '').toLowerCase()
  if (hash === 'apn') return { group: 'modem' }
  if (hash === 'system-settings') return { group: 'system', systemTab: 'settings' }
  if (hash === 'system-tools') return { group: 'system', systemTab: 'tools' }
  if (hash === 'system-metrics') return { group: 'system', systemTab: 'metrics' }
  if (GROUPS.has(hash as Group)) return { group: hash as Group }
  return { group: 'home' }
}

export default function App() {
  const [authed, setAuthed] = useState(hasToken())
  const [route, setRoute] = useState<{ group: Group; systemTab?: SystemTab }>(() => parseHash(location.hash))
  const group = route.group
  useEffect(() => {
    const sync = () => setRoute(parseHash(location.hash))
    window.addEventListener('hashchange', sync)
    window.addEventListener('popstate', sync)
    return () => {
      window.removeEventListener('hashchange', sync)
      window.removeEventListener('popstate', sync)
    }
  }, [])
  function navigate(next: Group, systemTab?: SystemTab) {
    const nextHash = next === 'modem' ? '#apn' : next === 'home' ? '' : next === 'system' && systemTab ? `#system-${systemTab}` : `#${next}`
    if (location.hash !== nextHash) {
      history.pushState(null, '', location.pathname + location.search + nextHash)
    }
    setRoute({ group: next, systemTab })
  }
  const { theme, toggle } = useTheme()
  const [lang, setLang] = useState<Lang>(getLang())
  const toggleLang = () => {
    const next = lang === 'zh' ? 'en' : 'zh'
    applyLang(next)
    setLang(next)
  }

  // The device screen (DevUI) follows the panel language: sent after sign-in and on
  // every switch. An agent without the endpoint simply keeps its language.
  useEffect(() => {
    if (authed) api.screenLanguageSet(lang).catch(() => {})
  }, [authed, lang])

  useEffect(() => {
    const onAuthExpired = () => setAuthed(false)
    window.addEventListener(AUTH_EXPIRED_EVENT, onAuthExpired)
    return () => window.removeEventListener(AUTH_EXPIRED_EVENT, onAuthExpired)
  }, [])

  if (!authed) {
    return (
      <>
        <Login key={lang} onAuthed={() => setAuthed(true)} lang={lang} onToggleLang={toggleLang} />
        <Toaster />
      </>
    )
  }

  return (
    <>
      {/* Remounting on a language switch re-renders every t() call; polled data is cached. */}
      <Fragment key={lang}>
      <HomeProvider fast={group === 'home' || group === 'signal'}>
        <Shell group={group} onNavigate={navigate} theme={theme} onToggleTheme={toggle} lang={lang} onToggleLang={toggleLang}>
          {group === 'home' && <HomePage onNavigate={navigate} />}
          {group === 'sms' && <SmsTab />}
          {group === 'shield' && <Shield />}
          {group === 'plus' && <Plus />}
          {group === 'uplink' && <UplinkPage />}
          {group === 'signal' && <SignalGroup />}
          {group === 'network' && <NetworkGroup />}
          {group === 'proxy' && <ProxyPage />}
          {group === 'devui' && <DevUIPage onOpenClock={() => navigate('system', 'settings')} />}
          {group === 'modem' && <ModemGroup />}
          {group === 'system' && (
            <SystemGroup
              tab={route.systemTab ?? 'metrics'}
              onTabChange={(next) => navigate('system', next)}
              onLogout={() => {
                clearToken()
                setAuthed(false)
              }}
            />
          )}
        </Shell>
      </HomeProvider>
      </Fragment>
      <Toaster />
      <ConfirmHost />
    </>
  )
}
