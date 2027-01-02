/***************************************************************************
 * PodBox Installer
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/

#include <QtTest>
#include "podboxversion.h"

using namespace PodboxVersion;

class TestPodboxVersion : public QObject
{
    Q_OBJECT

    private slots:
    void testCompare_data();
    void testCompare();
    void testParse();
};

void TestPodboxVersion::testCompare_data()
{
    QTest::addColumn<QString>("installed");
    QTest::addColumn<QString>("release");
    QTest::addColumn<bool>("podbox");
    QTest::addColumn<int>("expected");

    QTest::newRow("same") << "7388103e96-261228" << "7388103e96-261228"
                          << true << (int)UpToDate;
    QTest::newRow("same commit, built a day later")
        << "7388103e96-261229" << "7388103e96-261228" << true << (int)UpToDate;
    QTest::newRow("older") << "7388103e96-261228" << "66d88250d9-261230"
                           << true << (int)UpdateAvailable;
    QTest::newRow("newer") << "66d88250d9-261230" << "7388103e96-261228"
                           << true << (int)NewerThanRelease;
    QTest::newRow("same day, two commits")
        << "7388103e96-261228" << "66d88250d9-261228" << true
        << (int)UpdateAvailable;
    QTest::newRow("local") << "7388103e96M-261230" << "66d88250d9-261228"
                           << true << (int)LocalBuild;
    QTest::newRow("date only, same day")
        << "-261228" << "7388103e96-261228" << true << (int)UpToDate;
    QTest::newRow("date only, older")
        << "-261228" << "66d88250d9-261230" << true << (int)UpdateAvailable;
    QTest::newRow("upstream daily") << "c3a3f9f1d2-261228"
                                    << "66d88250d9-261230" << false
                                    << (int)NotPodbox;
    QTest::newRow("upstream release") << "4.0" << "66d88250d9-261230"
                                      << true << (int)NotPodbox;
    QTest::newRow("nothing") << "" << "66d88250d9-261230" << true
                             << (int)NotPodbox;
    QTest::newRow("no release") << "7388103e96-261228" << "" << true
                                << (int)NoRelease;
}

void TestPodboxVersion::testCompare()
{
    QFETCH(QString, installed);
    QFETCH(QString, release);
    QFETCH(bool, podbox);
    QFETCH(int, expected);
    QCOMPARE((int)compare(installed, release, podbox), expected);
}

void TestPodboxVersion::testParse()
{
    Parsed p = parse("7388103e96M-261228");
    QVERIFY(p.valid);
    QCOMPARE(p.commit, QString("7388103e96"));
    QVERIFY(p.modified);
    QCOMPARE(p.date, QDate(2026, 12, 28));
    QVERIFY(!parse("7388103e96-261332").valid);
}

QTEST_MAIN(TestPodboxVersion)

#include "test-podboxversion.moc"
