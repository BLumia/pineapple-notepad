#include "plugineditor.h"
#include "sciedit.h"

PluginEditor::PluginEditor(SciEdit *editor)
    : m_editor(editor)
{
}

sptr_t PluginEditor::send(unsigned int message, uptr_t wParam, sptr_t lParam)
{
    return m_editor->send(message, wParam, lParam);
}

QWidget *PluginEditor::widget()
{
    return m_editor;
}

QString PluginEditor::languageId() const
{
    return m_editor->languageId();
}
