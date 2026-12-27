// Lexers contributed at runtime (by plugins), looked up by name before the
// built-in Lexilla lexers.

#pragma once

#include <pineapple-notepad/plugin.h>

namespace LexerRegistry
{
void registerLexer(const Pn::LexerRegistration &lexer);
bool contains(const QString &name);
// A new lexer instance, or nullptr if no lexer of that name is registered.
Scintilla::ILexer5 *create(const QString &name);
// The style background callback of a registered lexer (may be empty).
std::function<QColor(int, const QColor &)> styleBackground(const QString &name);
// Styles of a registered lexer to draw invisible (may be empty).
QList<int> hiddenStyles(const QString &name);
// Remove all registrations (tests).
void clear();
}
