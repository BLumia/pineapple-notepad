#pragma once

#include "pluginmanager.h"

#include <QWidget>

class QTreeWidget;

// Settings page listing the plugins found, with a checkbox to turn each on
// or off. Changes take effect after a restart.
class PluginsPage : public QWidget
{
    Q_OBJECT
public:
    explicit PluginsPage(const QList<PluginManager::PluginInfo> &plugins, QWidget *parent = nullptr);

    bool hasChanged() const;
    // Write the choices to AppSettings (does not save the config file).
    void apply();
    // Reset the checkboxes from AppSettings.
    void syncToSaved();

Q_SIGNALS:
    void changed();

private:
    QList<PluginManager::PluginInfo> m_plugins;
    QTreeWidget *m_tree = nullptr;
};
