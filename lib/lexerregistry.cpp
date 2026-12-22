#include "lexerregistry.h"

#include <QHash>

namespace LexerRegistry
{

namespace {
QHash<QString, Pn::LexerRegistration> &registry()
{
    static QHash<QString, Pn::LexerRegistration> r;
    return r;
}
}

void registerLexer(const Pn::LexerRegistration &lexer)
{
    if (!lexer.name.isEmpty() && lexer.create) {
        registry().insert(lexer.name, lexer);
    }
}

bool contains(const QString &name)
{
    return registry().contains(name);
}

Scintilla::ILexer5 *create(const QString &name)
{
    const auto it = registry().constFind(name);
    return it == registry().constEnd() ? nullptr : it->create();
}

std::function<QColor(int, const QColor &)> styleBackground(const QString &name)
{
    const auto it = registry().constFind(name);
    return it == registry().constEnd() ? nullptr : it->styleBackground;
}

QList<int> hiddenStyles(const QString &name)
{
    const auto it = registry().constFind(name);
    return it == registry().constEnd() ? QList<int>() : it->hiddenStyles;
}

void clear()
{
    registry().clear();
}

}
