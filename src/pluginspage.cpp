#include "pluginspage.h"
#include "appsettings.h"

#include <QDesktopServices>
#include <QDir>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {
enum Column { NameColumn, VersionColumn, StatusColumn, LocationColumn };
}

PluginsPage::PluginsPage(const QList<PluginManager::PluginInfo> &plugins, QWidget *parent)
    : QWidget(parent)
    , m_plugins(plugins)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *hint = new QLabel(tr("Changes take effect after restarting Pineapple Notepad."), this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    m_tree = new QTreeWidget(this);
    m_tree->setRootIsDecorated(false);
    m_tree->setHeaderLabels({ tr("Plugin"), tr("Version"), tr("Status"), tr("Location") });
    m_tree->header()->setSectionResizeMode(NameColumn, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(VersionColumn, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(StatusColumn, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(LocationColumn, QHeaderView::Stretch);
    // Long paths keep their start (folder) and end (file name) visible.
    m_tree->setTextElideMode(Qt::ElideMiddle);
    layout->addWidget(m_tree, 1);

    for (const PluginManager::PluginInfo &info : std::as_const(m_plugins)) {
        auto *item = new QTreeWidgetItem(m_tree);
        item->setText(NameColumn, info.name);
        item->setText(VersionColumn, info.version);
        QString status;
        if (info.loaded) {
            status = tr("Loaded");
        } else if (!info.error.isEmpty()) {
            status = tr("Error");
        } else {
            status = tr("Not loaded");
        }
        item->setText(StatusColumn, status);
        item->setText(LocationColumn, QDir::toNativeSeparators(info.filePath));
        QString tooltip = info.description + QStringLiteral("\n\n") + QDir::toNativeSeparators(info.filePath);
        if (!info.error.isEmpty()) {
            tooltip += QStringLiteral("\n\n") + info.error;
        }
        for (int c = 0; c < m_tree->columnCount(); ++c) {
            item->setToolTip(c, tooltip);
        }
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setData(NameColumn, Qt::UserRole, info.id);
    }
    if (m_plugins.isEmpty()) {
        auto *item = new QTreeWidgetItem(m_tree);
        item->setText(NameColumn, tr("No plugins found."));
        item->setFlags(Qt::NoItemFlags);
    }
    syncToSaved();
    connect(m_tree, &QTreeWidget::itemChanged, this, &PluginsPage::changed);

    auto *openFolder = new QPushButton(QIcon::fromTheme(QStringLiteral("folder-open")),
                                       tr("Open User Plugin Folder"), this);
    connect(openFolder, &QPushButton::clicked, this, []() {
        const QString path = PluginManager::userPluginPath();
        QDir().mkpath(path);
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(openFolder);
    buttons->addStretch(1);
    layout->addLayout(buttons);
}

bool PluginsPage::hasChanged() const
{
    const QStringList enabled = AppSettings::enabledPlugins();
    const QStringList disabled = AppSettings::disabledPlugins();
    for (int i = 0; i < m_plugins.size(); ++i) {
        const bool savedOn = PluginManager::isEnabled(m_plugins[i], enabled, disabled);
        const bool nowOn = m_tree->topLevelItem(i)->checkState(NameColumn) == Qt::Checked;
        if (savedOn != nowOn) {
            return true;
        }
    }
    return false;
}

void PluginsPage::apply()
{
    QStringList enabled = AppSettings::enabledPlugins();
    QStringList disabled = AppSettings::disabledPlugins();
    for (int i = 0; i < m_plugins.size(); ++i) {
        const PluginManager::PluginInfo &info = m_plugins[i];
        const bool on = m_tree->topLevelItem(i)->checkState(NameColumn) == Qt::Checked;
        enabled.removeAll(info.id);
        disabled.removeAll(info.id);
        // Only record choices that differ from the plugin's default.
        if (on && !info.enabledByDefault) {
            enabled.append(info.id);
        } else if (!on && info.enabledByDefault) {
            disabled.append(info.id);
        }
    }
    AppSettings::setEnabledPlugins(enabled);
    AppSettings::setDisabledPlugins(disabled);
}

void PluginsPage::syncToSaved()
{
    const QSignalBlocker blocker(m_tree);
    const QStringList enabled = AppSettings::enabledPlugins();
    const QStringList disabled = AppSettings::disabledPlugins();
    for (int i = 0; i < m_plugins.size(); ++i) {
        const bool on = PluginManager::isEnabled(m_plugins[i], enabled, disabled);
        m_tree->topLevelItem(i)->setCheckState(NameColumn, on ? Qt::Checked : Qt::Unchecked);
    }
}
