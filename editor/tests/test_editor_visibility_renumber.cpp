// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The allowed desktops that the visibility commands on the editor's undo
// stack restore follow their desktops when the virtual desktops are
// renumbered. Desktop 1 of 4 is removed, so desktop 3 is desktop 2 now: an
// undo after the removal must restore "desktop 2", not "desktop 3".

#include <PhosphorEngine/DesktopRemap.h>

#include <QTest>

#include "EditorController.h"
#include "undo/UndoController.h"
#include "undo/commands/UpdateVisibilityCommand.h"

using PlasmaZones::UndoController;
using PlasmaZones::UpdateVisibilityCommand;

namespace {

UpdateVisibilityCommand* command(const QList<int>& oldDesktops, const QList<int>& newDesktops)
{
    return new UpdateVisibilityCommand(nullptr, {}, {}, oldDesktops, newDesktops, {}, {});
}

} // namespace

class TestEditorVisibilityRenumber : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void renumberMovesEveryVisibilityCommand()
    {
        UndoController undo;
        auto* top = command({3}, {3, 4});
        undo.push(top);
        undo.beginMacro(QStringLiteral("macro"));
        auto* child = command({1, 4}, {});
        undo.push(child);
        undo.endMacro();

        // Desktop 1 of 4 removed. Its number is held by the old desktop 2
        // now, so a setting of desktop 1 is lost.
        const PhosphorEngine::DesktopRemap remap = PhosphorEngine::DesktopRemap::removal(1, 4);
        const auto settingTarget = [&remap](int desktop) {
            return remap.settingTarget(desktop);
        };
        undo.forEachCommand([&settingTarget](QUndoCommand* entry) {
            if (auto* visibility = dynamic_cast<UpdateVisibilityCommand*>(entry)) {
                visibility->renumberDesktops(settingTarget);
            }
        });

        QCOMPARE(top->oldDesktops(), QList<int>{2});
        QCOMPARE(top->newDesktops(), (QList<int>{2, 3}));
        QCOMPARE(child->oldDesktops(), QList<int>{3});
        QVERIFY(child->newDesktops().isEmpty());
    }
};

// Link stubs: the command's undo and redo call these EditorController
// members. The commands here have no controller, so they never run.
namespace PlasmaZones {
void EditorController::setAllowedScreensDirect(const QStringList&)
{
}
void EditorController::setAllowedDesktopsDirect(const QList<int>&)
{
}
void EditorController::setAllowedActivitiesDirect(const QStringList&)
{
}
} // namespace PlasmaZones

QTEST_MAIN(TestEditorVisibilityRenumber)
#include "test_editor_visibility_renumber.moc"
