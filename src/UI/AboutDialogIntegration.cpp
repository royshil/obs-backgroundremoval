// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AboutDialogIntegration.hpp"

#include <exception>
#include <new>
#include <optional>

#include <QApplication>
#include <QDialog>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <PluginGlobal/PluginLoader.h>
#include <PluginGlobal/UpdateConfig.hpp>
#include <plugin-support.h>

#include "AboutDialog.hpp"

namespace AboutDialogIntegration
{

namespace
{

// The context object of the wait. Deleting it cancels the wait, with every connection it has made.
QPointer<QObject> g_waiter;

void scheduleModalDialogCheck(QObject *waiter, void (*callback)() noexcept);

// Runs callback unless a modal dialog is open. Otherwise waits for that dialog to close or to be destroyed, and
// checks again, since another modal dialog may open after it.
void checkModalDialog(QObject *waiter, void (*callback)() noexcept)
{
    QWidget *const modal = QApplication::activeModalWidget();
    if (!modal)
    {
        waiter->deleteLater();
        callback();
        return;
    }

    // A Qt callback, so no exception may leave it (SP-00020).
    const auto recheck = [modal, waiter, callback]() noexcept {
        try
        {
            QObject::disconnect(modal, nullptr, waiter, nullptr);
            scheduleModalDialogCheck(waiter, callback);
        }
        catch (const std::bad_alloc &)
        {
        }
        catch (const std::exception &exception)
        {
            obs_log_warning("Failed to wait for modal dialogs: %s", exception.what());
        }
        catch (...)
        {
            obs_log_warning("Failed to wait for modal dialogs: Unknown error");
        }
    };
    QObject::connect(modal, &QObject::destroyed, waiter, recheck);
    if (auto *const dialog = qobject_cast<QDialog *>(modal))
    {
        QObject::connect(dialog, &QDialog::finished, waiter, recheck);
    }
}

// Queued, so that the posted events before it run first. OBS posts the Auto-Configuration Wizard before
// OBS_FRONTEND_EVENT_FINISHED_LOADING, so the wizard is open when the first check runs.
void scheduleModalDialogCheck(QObject *waiter, void (*callback)() noexcept)
{
    // A Qt callback, so no exception may leave it (SP-00020).
    QTimer::singleShot(0, waiter, [waiter, callback]() noexcept {
        try
        {
            checkModalDialog(waiter, callback);
        }
        catch (const std::bad_alloc &)
        {
        }
        catch (const std::exception &exception)
        {
            obs_log_warning("Failed to check for modal dialogs: %s", exception.what());
        }
        catch (...)
        {
            obs_log_warning("Failed to check for modal dialogs: Unknown error");
        }
    });
}

} // namespace

bool runWhenNoModalDialog(void (*callback)() noexcept)
{
    auto *parent = static_cast<QWidget *>(obs_frontend_get_main_window());
    if (!parent)
    {
        obs_log_warning("Failed to wait for modal dialogs: main window is unavailable");
        return false;
    }

    cancelRunWhenNoModalDialog();

    auto *const waiter = new QObject(parent);
    g_waiter = waiter;
    scheduleModalDialogCheck(waiter, callback);
    return true;
}

void cancelRunWhenNoModalDialog() noexcept
{
    delete g_waiter.data();
}

bool show()
{
    auto *parent = static_cast<QWidget *>(obs_frontend_get_main_window());
    if (!parent)
    {
        obs_log(LOG_WARNING, "Failed to show the About dialog: main window is unavailable");
        return false;
    }

#ifdef PLUGIN_ENABLE_UPDATE_CHECKER
    const std::optional<bool> updateNotificationsEnabled = PluginGlobal::UpdateConfig::checkForUpdatesEnabled();
#else  // PLUGIN_ENABLE_UPDATE_CHECKER
    // This build never fetches the latest version, so the dialog has no setting to show or to save (SP-00017).
    const std::optional<bool> updateNotificationsEnabled = std::nullopt;
#endif // PLUGIN_ENABLE_UPDATE_CHECKER

    auto *dialog = new AboutDialog(QString::fromUtf8(PLUGIN_VERSION), parent, updateNotificationsEnabled);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
#ifdef PLUGIN_ENABLE_UPDATE_CHECKER
    // A Qt callback, so no exception may leave it (SP-00020).
    QObject::connect(dialog, &QDialog::finished, dialog, [dialog](int) noexcept {
        try
        {
            const bool enabled = dialog->updateNotificationsEnabled();
            if (!PluginGlobal::UpdateConfig::setCheckForUpdates(enabled))
            {
                obs_log(LOG_WARNING, "Failed to save the update notification setting to update.ini");
            }
            if (enabled && PluginGlobal::UpdateConfig::checkForUpdatesEnabled())
            {
                PluginGlobal::fetchRemoteLatestVersionAsync();
            }
        }
        catch (const std::bad_alloc &)
        {
        }
        catch (const std::exception &exception)
        {
            obs_log_warning("Failed to handle the closing of the About dialog: %s", exception.what());
        }
        catch (...)
        {
            obs_log_warning("Failed to handle the closing of the About dialog: Unknown error");
        }
    });
#endif // PLUGIN_ENABLE_UPDATE_CHECKER
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    return true;
}

} // namespace AboutDialogIntegration
