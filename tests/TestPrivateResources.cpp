// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/PrivateResources.h"
#include <QCoreApplication>

namespace {
void loadTestResources()
{
    QString error;
    if (!tbh::io::loadPrivateResources(qEnvironmentVariable("TBH_PRIVATE_LIBRARY"), &error))
        qFatal("The external test configuration requires a verified TBH_PRIVATE_LIBRARY.");
}
}

Q_COREAPP_STARTUP_FUNCTION(loadTestResources)
