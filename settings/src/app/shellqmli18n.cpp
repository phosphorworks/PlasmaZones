// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/shellqmli18n.h"

#include <QCoreApplication>

namespace Facet {

namespace {

constexpr const char* kShellTranslationContext = "plasmazones";

} // namespace

ShellLocalizedContext::ShellLocalizedContext(QObject* parent)
    : QObject(parent)
{
}

QString ShellLocalizedContext::substituteArgs(QString text, const QVariant& a1, const QVariant& a2, const QVariant& a3,
                                              const QVariant& a4, const QVariant& a5)
{
    QStringList args;
    for (const QVariant* arg : {&a1, &a2, &a3, &a4, &a5}) {
        if (!arg->isValid()) {
            break;
        }
        args << arg->toString();
    }
    QString out;
    out.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('%') && i + 1 < text.size()) {
            const QChar next = text.at(i + 1);
            if (next >= u'1' && next <= u'5') {
                const int digit = next.unicode() - u'0';
                if (digit <= args.size()) {
                    out += args.at(digit - 1);
                    ++i;
                    continue;
                }
            }
        }
        out += c;
    }
    return out;
}

QString ShellLocalizedContext::i18n(const QString& text, const QVariant& a1, const QVariant& a2, const QVariant& a3,
                                    const QVariant& a4, const QVariant& a5) const
{
    const QString result = QCoreApplication::translate(kShellTranslationContext, text.toUtf8().constData());
    return substituteArgs(result, a1, a2, a3, a4, a5);
}

QString ShellLocalizedContext::i18nc(const QString& context, const QString& text, const QVariant& a1,
                                     const QVariant& a2, const QVariant& a3, const QVariant& a4,
                                     const QVariant& a5) const
{
    const QString result =
        QCoreApplication::translate(kShellTranslationContext, text.toUtf8().constData(), context.toUtf8().constData());
    return substituteArgs(result, a1, a2, a3, a4, a5);
}

QString ShellLocalizedContext::i18np(const QString& singular, const QString& plural, int nRaw) const
{
    const int n = qMax(0, nRaw);
    const QByteArray key = singular.toUtf8();
    const QString probe = QCoreApplication::translate(kShellTranslationContext, key.constData());
    if (probe == singular) {
        QString result = (n == 1) ? singular : plural;
        result.replace(QLatin1String("%n"), QString::number(n));
        return result;
    }
    QString result = QCoreApplication::translate(kShellTranslationContext, key.constData(), nullptr, n);
    if (result.contains(QLatin1String("%n"))) {
        result.replace(QLatin1String("%n"), QString::number(n));
    }
    return result;
}

QString ShellLocalizedContext::i18ncp(const QString& context, const QString& singular, const QString& plural,
                                      int nRaw) const
{
    const int n = qMax(0, nRaw);
    const QByteArray key = singular.toUtf8();
    const QByteArray ctx = context.toUtf8();
    const QString probe = QCoreApplication::translate(kShellTranslationContext, key.constData(), ctx.constData());
    if (probe == singular) {
        QString result = (n == 1) ? singular : plural;
        result.replace(QLatin1String("%n"), QString::number(n));
        return result;
    }
    QString result = QCoreApplication::translate(kShellTranslationContext, key.constData(), ctx.constData(), n);
    if (result.contains(QLatin1String("%n"))) {
        result.replace(QLatin1String("%n"), QString::number(n));
    }
    return result;
}

} // namespace Facet
