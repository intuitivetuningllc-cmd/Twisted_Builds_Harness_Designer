// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "DevelopmentProfile.h"
#include <QTest>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>

using namespace Qt::StringLiterals;
using namespace tbh::app;

void TestBootLibrary::initTestCase()
{
    QVERIFY(m_settingsDirectory.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(configureIsolatedProfile(m_settingsDirectory.path()));
    QCoreApplication::setOrganizationName(u"tbh-tests"_s);
}

void TestBootLibrary::init()
{
    QCoreApplication::setOrganizationName(u"tbh-tests"_s);
    QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
}

QTEST_MAIN(TestBootLibrary)
