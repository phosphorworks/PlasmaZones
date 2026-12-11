// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorDBus/SingleInstanceService.h>

#include <QObject>
#include <QString>
#include <memory>

namespace PlasmaZones {

class PageRegistry;

/**
 * @brief Owns the settings app's D-Bus single-instance lifecycle.
 *
 * Mirror of `EditorLaunchController`: keeps the transport concerns (D-Bus name
 * ownership, forwarded launch dispatch) apart from the page state, which it
 * reaches only through `PageRegistry`.
 *
 * Owns:
 *   - The `SingleInstanceService` RAII handle for `org.phosphor_works.Facet`
 *     on the session bus.
 *   - `handleSetActivePage()` — the forwarded-launch entry point that a second
 *     launcher invokes via `SettingsAppAdaptor::setActivePage`.
 *
 * Holds a non-owning pointer to the `PageRegistry`. The registry must outlive
 * this object (main.cpp guarantees this by declaring the controller that owns
 * it first and the launcher second, so reverse destruction order tears down
 * the launcher while the registry is still alive).
 */
class SettingsLaunchController : public QObject
{
    Q_OBJECT

public:
    /**
     * @param pages  The page registry this launcher navigates.
     *               Must outlive this object.
     * @param parent     Optional QObject parent.
     */
    explicit SettingsLaunchController(PageRegistry* pages, QObject* parent = nullptr);
    ~SettingsLaunchController() override;

    /**
     * @brief Claim the well-known D-Bus name and export this object as the
     * forwarded-launch receiver.
     *
     * @return true on success, false if another process holds the name or
     *         the D-Bus registration failed.
     */
    bool registerDBusService();

    /**
     * @brief Entry point for a forwarded `--page` request.
     *
     * Called by `SettingsAppAdaptor::setActivePage` when a second launcher
     * hands off its CLI arg over D-Bus. Delegates to
     * `PageRegistry::navigateTo`. Does NOT try to raise the window:
     * programmatic focus-steal is unreliable on Wayland (see PR #314).
     */
    void handleSetActivePage(const QString& page);

private:
    PageRegistry* m_pages; ///< Non-owning; must outlive this object.
    std::unique_ptr<PhosphorDBus::SingleInstanceService> m_singleInstance;
};

} // namespace PlasmaZones
