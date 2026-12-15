// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QPointer>
#include <QStringList>
#include <QUndoCommand>

#include <functional>

namespace PlasmaZones {

class EditorController;

/**
 * @brief Command for updating layout visibility allow-lists
 *
 * Enables undo/redo for per-screen/desktop/activity visibility changes.
 * Stores old and new state for all three allow-lists.
 */
class UpdateVisibilityCommand : public QUndoCommand
{
public:
    explicit UpdateVisibilityCommand(QPointer<EditorController> editorController, const QStringList& oldScreens,
                                     const QStringList& newScreens, const QList<int>& oldDesktops,
                                     const QList<int>& newDesktops, const QStringList& oldActivities,
                                     const QStringList& newActivities, const QString& text = QString(),
                                     QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

    /// Moves the desktop lists of the command with their desktops after the
    /// virtual desktops were renumbered, so that an undo or a redo restores
    /// the same desktops. @p settingTarget is as for
    /// PhosphorZones::LayoutUtils::renumberAllowedDesktopList.
    void renumberDesktops(const std::function<int(int)>& settingTarget);

    /// The desktop list that undo restores.
    QList<int> oldDesktops() const
    {
        return m_oldDesktops;
    }
    /// The desktop list that redo restores.
    QList<int> newDesktops() const
    {
        return m_newDesktops;
    }

private:
    QPointer<EditorController> m_editorController;
    QStringList m_oldScreens;
    QStringList m_newScreens;
    QList<int> m_oldDesktops;
    QList<int> m_newDesktops;
    QStringList m_oldActivities;
    QStringList m_newActivities;
};

} // namespace PlasmaZones
