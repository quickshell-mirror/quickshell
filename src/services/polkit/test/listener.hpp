#pragma once

#include <qobject.h>
#include <qtmetamacros.h>

class TestPolkitListener: public QObject {
	Q_OBJECT;

private slots:
	static void details_data(); // NOLINT
	static void details();
};
