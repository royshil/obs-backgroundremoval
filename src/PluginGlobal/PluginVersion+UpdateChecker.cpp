// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginVersion.hpp"

#include <cstddef>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string_view>

#include <curl/curl.h>

// curl_global_init is called on the fetch thread while OBS runs other threads, which libcurl allows only
// where it is thread-safe: from 7.84.0, when libcurl is built with atomics or SRWLOCK, as the libcurl of
// every supported platform is (SP-00019).
#if LIBCURL_VERSION_NUM < 0x075400
#error "libcurl 7.84.0 or later is required for a thread-safe curl_global_init"
#endif

namespace PluginGlobal
{

namespace
{

constinit std::mutex g_latestRemoteVersionMutex;
constinit SemVer g_latestRemoteVersion;

struct CurlHandle
{
    CURL *curl{nullptr};

    CurlHandle()
    {
        if (CURLcode res = curl_global_init(CURL_GLOBAL_DEFAULT); res != CURLE_OK)
        {
            obs_log_warning("Failed to initialize cURL globally: %s", curl_easy_strerror(res));
            throw std::runtime_error("Failed to initialize cURL globally");
        }

        curl = curl_easy_init();
        if (!curl)
        {
            curl_global_cleanup();
            obs_log_warning("Failed to initialize cURL handle");
            throw std::runtime_error("Failed to initialize cURL handle");
        }
    }

    CurlHandle(const CurlHandle &) = delete;
    CurlHandle &operator=(const CurlHandle &) = delete;

    ~CurlHandle()
    {
        if (curl)
        {
            curl_easy_cleanup(curl);
        }
        curl = nullptr;
        curl_global_cleanup();
    }
};

// Dynamic string: receiving the response is the feature itself. It arrives in pieces that are appended, and its
// trailing whitespace is cut (SP-00021).
struct RemoteSemverBuffer
{
    char data[1024];
    std::size_t size{0};

    // A response that does not fit in data is an error.
    static std::size_t writeCallback(void *contents, std::size_t size, std::size_t nmemb, void *userp) noexcept
    {
        auto *const buf = static_cast<RemoteSemverBuffer *>(userp);

        if (buf == nullptr)
        {
            return CURL_WRITEFUNC_ERROR;
        }
        else if (size == 0 || nmemb == 0)
        {
            return 0;
        }

        const std::size_t available = sizeof(buf->data) - buf->size;
        if (nmemb > available / size)
        {
            return CURL_WRITEFUNC_ERROR;
        }

        const std::size_t nbytes = size * nmemb;
        for (std::size_t i = 0; i < nbytes; i += 1)
        {
            buf->data[buf->size + i] = static_cast<const char *>(contents)[i];
        }
        buf->size += nbytes;

        return nbytes;
    }

    // The received bytes without trailing whitespace.
    std::string_view view() const noexcept
    {
        std::string_view str(data, size);
        while (!str.empty() && (str.back() == ' ' || str.back() == '\t' || str.back() == '\r' || str.back() == '\n'))
        {
            str.remove_suffix(1);
        }
        return str;
    }
};

} // namespace

bool fetchLatestRemoteVersion() noexcept
try
{
    CurlHandle curlHandle;
    CURL *curl = curlHandle.curl;

    RemoteSemverBuffer buf;

    curl_easy_setopt(curl, CURLOPT_URL, PLUGIN_LATEST_VERSION_URL);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, PLUGIN_NAME "/" PLUGIN_VERSION);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &RemoteSemverBuffer::writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    if (const CURLcode res = curl_easy_perform(curl); res != CURLE_OK)
    {
        obs_log_warning("Failed to fetch latest remote version: %s", curl_easy_strerror(res));
        return false;
    }

    long statusCode = 0;
    if (const CURLcode res = curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode); res != CURLE_OK)
    {
        obs_log_warning("Failed to get HTTP status of latest remote version request: %s", curl_easy_strerror(res));
        return false;
    }
    else if (statusCode / 100 != 2)
    {
        obs_log_warning("Failed to fetch latest remote version with HTTP status: %ld", statusCode);
        return false;
    }

    const std::string_view body = buf.view();
    SemVer version;
    if (!version.parse(body))
    {
        obs_log_warning("Failed to parse latest remote version: %.*s", static_cast<int>(body.size()), body.data());
        return false;
    }

    std::lock_guard lock(g_latestRemoteVersionMutex);
    g_latestRemoteVersion = version;
    return true;
}
catch (const std::bad_alloc &)
{
    return false;
}
catch (const std::exception &e)
{
    obs_log_warning("Exception occurred while fetching latest remote version: %s", e.what());
    return false;
}
catch (...)
{
    obs_log_warning("Unknown exception occurred while fetching latest remote version");
    return false;
}

SemVer latestRemoteVersion() noexcept
try
{
    std::lock_guard lock(g_latestRemoteVersionMutex);
    return g_latestRemoteVersion;
}
catch (const std::bad_alloc &)
{
    return SemVer{};
}
catch (const std::exception &e)
{
    obs_log_warning("Failed to read latest remote version: %s", e.what());
    return SemVer{};
}
catch (...)
{
    obs_log_warning("Unknown exception occurred while reading latest remote version");
    return SemVer{};
}

void clearLatestRemoteVersion() noexcept
try
{
    std::lock_guard lock(g_latestRemoteVersionMutex);
    g_latestRemoteVersion = SemVer{};
}
catch (const std::bad_alloc &)
{
}
catch (const std::exception &e)
{
    obs_log_warning("Failed to clear the latest remote version: %s", e.what());
}
catch (...)
{
    obs_log_warning("Failed to clear the latest remote version: Unknown error");
}

} // namespace PluginGlobal
