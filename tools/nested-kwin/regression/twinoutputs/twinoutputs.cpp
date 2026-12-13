// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// An LD_PRELOAD library for the regression probes with flag T. Every output
// whose connector starts with "Virtual-" reports one manufacturer and one
// model, as two monitors of the same model do. The nested compositor's
// virtual outputs have no EDID, so this is the only way to give them the same
// screen id base and see the id of one flip between its bare and its
// connector-qualified form when the other is turned off or on. The serial
// number stays empty on both sides. The effect reads the serial from the
// compositor's own QScreen, whose name is not a Virtual-* connector.
//
// It replaces the QScreen accessors, which the daemon reads, and the
// KWin::LogicalOutput accessors, which the effect reads inside the
// compositor. It is a test tool. Nothing installs or ships it.

#include <QScreen>
#include <QString>

#include <dlfcn.h>

namespace KWin {
// The accessors that this library replaces. The real class is in libkwin;
// only the mangled names have to match.
class LogicalOutput
{
public:
    QString manufacturer() const;
    QString model() const;
};
} // namespace KWin

namespace {

const QString kManufacturer = QStringLiteral("TST");
const QString kModel = QStringLiteral("Twin");

bool isTwin(const QString& connector)
{
    return connector.startsWith(QLatin1String("Virtual-"));
}

// Looked up when it is called, so that the daemon, which has no libkwin,
// loads this library too.
QString connectorOf(const KWin::LogicalOutput* output)
{
    using NameFn = QString (*)(const KWin::LogicalOutput*);
    static const auto name = reinterpret_cast<NameFn>(dlsym(RTLD_DEFAULT, "_ZNK4KWin13LogicalOutput4nameEv"));
    return name ? name(output) : QString();
}

} // namespace

#define TWIN_EXPORT __attribute__((visibility("default")))

TWIN_EXPORT QString QScreen::manufacturer() const
{
    return isTwin(name()) ? kManufacturer : QString();
}

TWIN_EXPORT QString QScreen::model() const
{
    return isTwin(name()) ? kModel : QString();
}

TWIN_EXPORT QString KWin::LogicalOutput::manufacturer() const
{
    return isTwin(connectorOf(this)) ? kManufacturer : QString();
}

TWIN_EXPORT QString KWin::LogicalOutput::model() const
{
    return isTwin(connectorOf(this)) ? kModel : QString();
}
