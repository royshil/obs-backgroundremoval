/*
 * SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <array>
#include <compare>
#include <cstddef>
#include <string_view>

namespace PluginGlobal
{

class SemVer
{
  public:
    struct ComparablePreRelease
    {
        std::string_view str;

        constexpr auto operator<=>(const ComparablePreRelease &other) const noexcept
        {
            const std::string_view lhs = str, rhs = other.str;

            if (lhs.empty() && rhs.empty())
            {
                return std::strong_ordering::equal;
            }
            else if (lhs.empty())
            {
                return std::strong_ordering::greater;
            }
            else if (rhs.empty())
            {
                return std::strong_ordering::less;
            }

            std::size_t i = 0, start = 0;

            while (i < lhs.size() && i < rhs.size() && lhs[i] == rhs[i])
            {
                if (lhs[i] == '.')
                {
                    start = i + 1;
                }
                i += 1;
            }

            if (i == lhs.size() && i == rhs.size())
            {
                return std::strong_ordering::equal;
            }
            else if (i == lhs.size() && rhs[i] == '.')
            {
                return std::strong_ordering::less;
            }
            else if (i == rhs.size() && lhs[i] == '.')
            {
                return std::strong_ordering::greater;
            }

            bool prefixIsNum = true;
            for (std::size_t k = start; k < i && prefixIsNum; k += 1)
            {
                if (lhs[k] < '0' || lhs[k] > '9')
                {
                    prefixIsNum = false;
                }
            }

            bool lhsIsNum = prefixIsNum;
            while (i < lhs.size() && lhs[i] != '.')
            {
                if (lhsIsNum && (lhs[i] < '0' || lhs[i] > '9'))
                {
                    lhsIsNum = false;
                }
                i += 1;
            }

            bool rhsIsNum = prefixIsNum;
            std::size_t j = start;
            while (j < rhs.size() && rhs[j] != '.')
            {
                if (rhsIsNum && (rhs[j] < '0' || rhs[j] > '9'))
                {
                    rhsIsNum = false;
                }
                j += 1;
            }

            if (!lhsIsNum && rhsIsNum)
            {
                return std::strong_ordering::greater;
            }
            else if (lhsIsNum && !rhsIsNum)
            {
                return std::strong_ordering::less;
            }
            else if (lhsIsNum && i != j)
            {
                return i <=> j;
            }
            else
            {
                return lhs.substr(start, i - start) <=> rhs.substr(start, j - start);
            }
        }

        constexpr bool operator==(const ComparablePreRelease &other) const noexcept
        {
            return str == other.str;
        }
    };

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return code == '\0';
    }

    [[nodiscard]] constexpr long long majorVersion() const noexcept
    {
        return version[0];
    }

    [[nodiscard]] constexpr long long minorVersion() const noexcept
    {
        return version[1];
    }

    [[nodiscard]] constexpr long long patchVersion() const noexcept
    {
        return version[2];
    }

    [[nodiscard]] constexpr std::string_view preRelease() const noexcept
    {
        return {preReleaseBuf.data(), preReleaseLen};
    }

    [[nodiscard]] constexpr ComparablePreRelease comparablePreRelease() const noexcept
    {
        return {preRelease()};
    }

    [[nodiscard]] constexpr std::string_view build() const noexcept
    {
        return {buildBuf.data(), buildLen};
    }

    constexpr bool parse(const std::string_view str) noexcept
    {
        std::size_t i = 0;

        char phrase = '0';
        std::size_t ph_start = 0;
        std::size_t ph_pos = 0;

        std::size_t j = 0;

        preReleaseLen = 0;
        buildLen = 0;

        for (;;)
        {
            switch (phrase)
            {
            case '\0': /* acceptable end */
                if (i == str.size())
                {
                    code = '\0';
                    return true;
                }
                else
                {
                    phrase = 'u'; /* unexpected char */
                    continue;
                }

            case '0': /* <version core> */
                ph_start = i;

                if (i < str.size() && str[i] == '0')
                {
                    version[ph_pos] = 0;
                    i += 1;
                }
                else if (i < str.size() && str[i] >= '1' && str[i] <= '9')
                {
                    version[ph_pos] = str[i] - '0';
                    i += 1;
                    while (i < str.size() && str[i] >= '0' && str[i] <= '9' && i - ph_start < 18)
                    {
                        version[ph_pos] = version[ph_pos] * 10 + (str[i] - '0');
                        i += 1;
                    }

                    if (i < str.size() && str[i] >= '0' && str[i] <= '9')
                    {
                        phrase = 'o'; /* too large number */
                        continue;
                    }
                }
                else
                {
                    phrase = 'u'; /* unexpected char */
                    continue;
                }

                if (ph_pos < 2)
                {
                    if (i < str.size() && str[i] == '.')
                    {
                        i += 1;
                        phrase = '0'; /* <version core> */
                        ph_pos += 1;  /* next version core component */
                        continue;
                    }
                    else
                    {
                        phrase = 'u'; /* unexpected char */
                        continue;
                    }
                }

                if (i < str.size() && (str[i] == '-' || str[i] == '+'))
                {
                    phrase = str[i]; /* <pre-release> or <build> */
                    i += 1;
                    ph_start = i;
                    ph_pos = i;
                    continue;
                }
                else
                {
                    phrase = '\0'; /* acceptable end */
                    continue;
                }
            case '-': /* <pre-release> */
            case '+': /* <build> */
            {
                while (i < str.size() && str[i] >= '0' && str[i] <= '9')
                {
                    i += 1;
                }

                j = i; /* end of the leading digits */

                while (i < str.size() && ((str[i] == '-') || (str[i] >= '0' && str[i] <= '9') ||
                                          (str[i] >= 'A' && str[i] <= 'Z') || (str[i] >= 'a' && str[i] <= 'z')))
                {
                    i += 1;
                }

                if (i == ph_pos)
                {
                    phrase = 'u'; /* empty identifier */
                    continue;
                }
                else if (phrase == '-' && j == i && i - ph_pos > 1 && str[ph_pos] == '0')
                {
                    phrase = 'z'; /* leading zero in numeric identifier */
                    continue;
                }
                else if (i < str.size() && str[i] == '.')
                {
                    i += 1;
                    ph_pos = i; /* next identifier */
                    continue;
                }
                else
                {
                    phrase |= 0x40; /* <pre-release> copy: m, <build> copy: k */
                    continue;
                }
            }

            case 'm': /* <pre-release> copy: data[ph_start] to data[i - 1] */
                if (i - ph_start > preReleaseBuf.size())
                {
                    phrase = 'f'; /* buffer full */
                    continue;
                }

                for (j = ph_start; j < i; j++)
                {
                    preReleaseBuf[j - ph_start] = str[j];
                }
                preReleaseLen = i - ph_start;

                if (i < str.size() && str[i] == '+')
                {
                    phrase = '+'; /* <build> */
                    i += 1;
                    ph_start = i;
                    ph_pos = i;
                    continue;
                }
                else
                {
                    phrase = '\0'; /* acceptable end */
                    continue;
                }
            case 'k': /* <build> copy: data[ph_start] to data[i - 1] */
                if (i - ph_start > buildBuf.size())
                {
                    phrase = 'f'; /* buffer full */
                    continue;
                }

                for (j = ph_start; j < i; j++)
                {
                    buildBuf[j - ph_start] = str[j];
                }
                buildLen = i - ph_start;

                phrase = '\0'; /* acceptable end */
                continue;
            default: /* rejected */
                version[0] = 0;
                version[1] = 0;
                version[2] = 0;

                preReleaseLen = 0;
                buildLen = 0;

                break;
            }

            break;
        }

        code = phrase;
        return false;
    }

    // A version that is not valid is ordered with no version, not even itself, as NaN is: an invalid
    // version string is an ordinary input, and every comparison with it is false.
    constexpr std::partial_ordering operator<=>(const SemVer &other) const noexcept
    {
        if (!isValid() || !other.isValid())
        {
            return std::partial_ordering::unordered;
        }
        if (const auto cmp = version <=> other.version; cmp != 0)
        {
            return cmp;
        }
        return comparablePreRelease() <=> other.comparablePreRelease();
    }

    constexpr bool operator==(const SemVer &other) const noexcept
    {
        return isValid() && other.isValid() && version == other.version &&
               comparablePreRelease() == other.comparablePreRelease();
    }

    constexpr SemVer() noexcept
    {
    }

    explicit constexpr SemVer(std::string_view str) noexcept
    {
        parse(str);
    }

  private:
    char code{'0'};
    std::array<long long, 3> version{};
    std::array<char, 100> preReleaseBuf{};
    std::size_t preReleaseLen{0};
    std::array<char, 100> buildBuf{};
    std::size_t buildLen{0};
};

} // namespace PluginGlobal
