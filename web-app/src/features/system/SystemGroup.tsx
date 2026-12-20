import { useState } from 'react'
import { t } from '../../i18n'
import { Tabs } from '../../ui/Tabs'
import MetricsTab from './MetricsTab'
import ToolsTab from './ToolsTab'
import { PageHeader } from '../../ui/primitives'
import SettingsTab from './SettingsTab'

type Tab = 'metrics' | 'tools' | 'settings'

export default function SystemGroup({ onLogout, tab = 'metrics', onTabChange }: { onLogout: () => void; tab?: Tab; onTabChange?: (next: Tab) => void }) {
  const [localTab, setLocalTab] = useState<Tab>(tab)
  const active = onTabChange ? tab : localTab
  const setTab = onTabChange ?? setLocalTab

  return (
    <div className="space-y-4">
      <PageHeader title={t('System')} sub={t('Health metrics, diagnostic tools and device controls')} />

      <Tabs
        tabs={[
          { id: 'metrics', label: t('Metrics') },
          { id: 'tools', label: t('Tools') },
          { id: 'settings', label: t('Settings') },
        ]}
        active={active}
        onChange={setTab}
      />

      {active === 'metrics' && <MetricsTab />}
      {active === 'tools' && <ToolsTab />}
      {active === 'settings' && <SettingsTab onLogout={onLogout} />}
    </div>
  )
}
