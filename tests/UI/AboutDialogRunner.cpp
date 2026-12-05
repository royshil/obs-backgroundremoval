// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <UI/AboutDialog.hpp>

#include "palette.hpp"

#include <QApplication>
#include <QDebug>
#include <QString>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include <plugin-support.h>

#define PLUGIN_VERSION "0.0.0"

// AboutDialog.cpp logs through blog of libobs, which the runner does not link, so it is written to stderr here.
extern "C" void blog(int, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
    std::fputc('\n', stderr);
}

int main(int argc, char *argv[])
{
    const QString paletteName = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("Yami_dark");
    YamiVariant variant;
    if (paletteName == QStringLiteral("Yami_dark"))
    {
        variant = YamiVariant::Dark;
    }
    else if (paletteName == QStringLiteral("Yami_light"))
    {
        variant = YamiVariant::Light;
    }
    else
    {
        qCritical().noquote() << "Unknown palette:" << paletteName << "\nExpected Yami_dark or Yami_light.";
        return EXIT_FAILURE;
    }

    QApplication application(argc, argv);
    application.setPalette(yamiPalette(application.palette(), variant));
    application.setStyleSheet(yamiStyleSheet(variant));
    AboutDialog dialog(QStringLiteral(PLUGIN_VERSION), QStringLiteral(ABOUT_DIALOG_LOGO_FILE));
    dialog.show();
    return application.exec();
}
