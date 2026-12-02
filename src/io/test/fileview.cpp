#include "fileview.hpp"
#include <csignal>

#include <qfile.h>
#include <qfiledevice.h>
#include <qsignalspy.h>
#include <qtemporarydir.h>
#include <qtest.h>
#include <qtestcase.h>
#include <sys/resource.h>

#include "../fileview.hpp"

using namespace qs::io;

void TestFileView::atomicCommitFailure() {
	const QTemporaryDir dir;
	QVERIFY(dir.isValid());
	auto path = dir.filePath("state.json");

	{
		QFile seed(path);
		QVERIFY(seed.open(QFile::WriteOnly));
		QVERIFY(seed.write("initial") == 7);
	}

	auto view = FileView();
	view.bindablePrintErrors().setValue(false);
	view.bindableBlockWrites().setValue(true);
	view.setPath(path);
	QVERIFY(view.waitForJob());
	QCOMPARE(view.text(), "initial");

	auto savedSpy = QSignalSpy(&view, &FileView::saved);
	auto saveFailedSpy = QSignalSpy(&view, &FileView::saveFailed);
	auto textChangedSpy = QSignalSpy(&view, &FileView::textChanged);

	auto oldHandler = signal(SIGXFSZ, SIG_IGN); // NOLINT (misc-include-cleaner)
	rlimit oldLimit {};
	QVERIFY(getrlimit(RLIMIT_FSIZE, &oldLimit) == 0);
	const rlimit zeroLimit {.rlim_cur = 0, .rlim_max = oldLimit.rlim_max};
	QVERIFY(setrlimit(RLIMIT_FSIZE, &zeroLimit) == 0);

	view.setText("updated");

	QVERIFY(setrlimit(RLIMIT_FSIZE, &oldLimit) == 0);
	signal(SIGXFSZ, oldHandler);

	QCOMPARE(savedSpy.count(), 0);
	QCOMPARE(saveFailedSpy.count(), 1);
	QCOMPARE(textChangedSpy.count(), 0);
	QCOMPARE(view.text(), "initial");

	view.setText("updated");
	QCOMPARE(savedSpy.count(), 1);
	QCOMPARE(view.text(), "updated");

	QFile check(path);
	QVERIFY(check.open(QFile::ReadOnly));
	QCOMPARE(check.readAll(), "updated");
}

void TestFileView::retryAfterSaveFailure() {
	const QTemporaryDir dir;
	QVERIFY(dir.isValid());
	auto path = dir.filePath("new.json");

	QVERIFY(QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));

	auto view = FileView();
	view.bindablePrintErrors().setValue(false);

	auto savedSpy = QSignalSpy(&view, &FileView::saved);
	auto saveFailedSpy = QSignalSpy(&view, &FileView::saveFailed);
	auto textChangedSpy = QSignalSpy(&view, &FileView::textChanged);

	QObject::connect(&view, &FileView::saveFailed, &view, [&]() {
		if (saveFailedSpy.count() < 2) return;
		QVERIFY(
		    QFile::setPermissions(
		        dir.path(),
		        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
		    )
		);
		view.setText("created");
	});

	view.setPath(path);
	view.setText("superseded");
	view.setText("created");

	QVERIFY(savedSpy.wait(500));
	QCOMPARE(saveFailedSpy.count(), 2);
	QCOMPARE(savedSpy.count(), 1);
	QCOMPARE(textChangedSpy.count(), 1);
	QCOMPARE(view.property("loaded").toBool(), true);
	QCOMPARE(view.text(), "created");

	QFile check(path);
	QVERIFY(check.open(QFile::ReadOnly));
	QCOMPARE(check.readAll(), "created");
}

QTEST_MAIN(TestFileView);
