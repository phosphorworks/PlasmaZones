// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QUndoStack>

#include <functional>

namespace PlasmaZones {

/**
 * @brief Manages QUndoStack and exposes undo/redo state to QML
 *
 * Provides undo/redo functionality for the layout editor.
 * Manages command history and exposes state to QML for UI updates.
 */
class UndoController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY canRedoChanged)
    Q_PROPERTY(QString undoText READ undoText NOTIFY undoTextChanged)
    Q_PROPERTY(QString redoText READ redoText NOTIFY redoTextChanged)

public:
    explicit UndoController(QObject* parent = nullptr);
    ~UndoController() override = default;

    // Property getters
    bool canUndo() const;
    bool canRedo() const;
    QString undoText() const;
    QString redoText() const;

public Q_SLOTS:
    /**
     * @brief Undo last operation
     */
    void undo();

    /**
     * @brief Redo last undone operation
     */
    void redo();

    /**
     * @brief Clear undo stack
     */
    void clear();

    /**
     * @brief Mark stack as clean (after save)
     */
    void setClean();

    /**
     * @brief Check if stack is clean
     */
    bool isClean() const;

    /**
     * @brief Push command onto undo stack
     * @param command Command to push (QUndoStack takes ownership)
     */
    void push(QUndoCommand* command);

    /**
     * @brief Begin a command macro (groups multiple commands as single undo step)
     * @param text Description of the macro for undo menu
     */
    void beginMacro(const QString& text);

    /**
     * @brief End the current command macro
     */
    void endMacro();

public:
    /**
     * @brief Visit every command on the stack, the children of a macro too
     */
    void forEachCommand(const std::function<void(QUndoCommand*)>& visit);

Q_SIGNALS:
    void canUndoChanged();
    void canRedoChanged();
    void undoTextChanged();
    void redoTextChanged();
    /// Emitted when an undo/redo/push step modifies document state (excludes
    /// selection-only ChangeSelection commands and stack clears).
    void documentStateStepped();
    /// Forwarded QUndoStack::cleanChanged: true when the stack is back at
    /// its clean index (the last setClean, or empty). Lets the controller
    /// derive the dirty flag where every edit is a command on this stack.
    void cleanStateChanged(bool clean);

private Q_SLOTS:
    /**
     * @brief Handle undo stack index changes
     */
    void onIndexChanged(int idx);

    /**
     * @brief Handle undo stack clean state changes
     */
    void onCleanChanged(bool clean);

private:
    /**
     * @brief Update property values and emit signals
     */
    void updateProperties();

    QUndoStack* m_undoStack = nullptr; // Owned by this (parent-based ownership)
    int m_lastIndex = 0;

    // Cached property values
    bool m_canUndo = false;
    bool m_canRedo = false;
    QString m_undoText;
    QString m_redoText;
};

} // namespace PlasmaZones
