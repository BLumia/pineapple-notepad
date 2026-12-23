#pragma once

#include <pineapple-notepad/plugin.h>

class SciEdit;

// Pn::Editor view of a SciEdit, handed to plugins. Owned by the SciEdit.
class PluginEditor final : public Pn::Editor
{
public:
    explicit PluginEditor(SciEdit *editor);

    sptr_t send(unsigned int message, uptr_t wParam = 0, sptr_t lParam = 0) override;
    QWidget *widget() override;
    QString languageId() const override;

private:
    SciEdit *m_editor;
};
