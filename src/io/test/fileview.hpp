#pragma once

#include <qobject.h>
#include <qtmetamacros.h>

class TestFileView: public QObject {
	Q_OBJECT;

private slots:
	static void atomicCommitFailure();
	static void retryAfterSaveFailure();
};
