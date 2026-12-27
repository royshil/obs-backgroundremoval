// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <exception>
#include <new>
#include <type_traits>

#include <plugin-support.h>

namespace PluginGlobal
{

/// Starts or advances the modal wait. On ordinary failure, only the fallback runs (SP-00018).
template <typename Wait, typename Fallback>
void runStartupWait(const char *operation, Wait wait, Fallback fallback) noexcept
{
    static_assert(std::is_nothrow_invocable_v<Fallback>);
    try
    {
        if (wait())
        {
            return;
        }
    }
    catch (const std::bad_alloc &)
    {
        return;
    }
    catch (const std::exception &exception)
    {
        obs_log_warning("%s: %s", operation, exception.what());
    }
    catch (...)
    {
        obs_log_warning("%s: Unknown error", operation);
    }
    fallback();
}

} // namespace PluginGlobal
