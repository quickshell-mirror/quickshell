#include "dbusimage.hpp"

#include <qbytearray.h>
#include <qbytearrayview.h>
#include <qdbusargument.h>
#include <qimage.h>
#include <qloggingcategory.h>
#include <qsize.h>
#include <qsysinfo.h>
#include <qtypes.h>

#include "../../core/logcat.hpp"

namespace qs::service::notifications {

// NOLINTNEXTLINE(misc-use-internal-linkage)
QS_DECLARE_LOGGING_CATEGORY(logNotifications); // server.cpp

QImage DBusNotificationImage::createImage() const {
	auto format = this->hasAlpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888;

	return QImage(
	    reinterpret_cast<const uchar*>(this->data.data()),
	    this->width,
	    this->height,
	    static_cast<qsizetype>(this->width) * (this->hasAlpha ? 4 : 3),
	    format
	);
}

const QDBusArgument& operator>>(const QDBusArgument& argument, DBusNotificationImage& pixmap) {
	// Reading a value of another type aborts in libdbus.
	if (argument.currentSignature() != "(iiibiiay)") {
		qCWarning(logNotifications) << "Unable to parse pixmap as its type is incorrect. Got"
		                            << argument.currentSignature() << "expected (iiibiiay)";
		pixmap.data.clear();
		return argument;
	}

	argument.beginStructure();
	argument >> pixmap.width;
	argument >> pixmap.height;
	auto rowstride = qdbus_cast<qint32>(argument);
	argument >> pixmap.hasAlpha;
	auto sampleBits = qdbus_cast<qint32>(argument);
	auto channels = qdbus_cast<qint32>(argument);
	argument >> pixmap.data;
	argument.endStructure();

	auto expectedChannels = pixmap.hasAlpha ? 4 : 3;
	auto rowBytes = static_cast<qsizetype>(pixmap.width) * expectedChannels;

	auto valid = false;
	if (sampleBits != 8) {
		qCWarning(logNotifications) << "Unable to parse pixmap as sample count is incorrect. Got"
		                            << sampleBits << "expected" << 8;
	} else if (channels != expectedChannels) {
		qCWarning(logNotifications) << "Unable to parse pixmap as channel count is incorrect."
		                            << "Got " << channels << "expected" << expectedChannels;
	} else if (pixmap.width <= 0 || pixmap.height <= 0) {
		qCWarning(logNotifications) << "Unable to parse pixmap as its size is invalid. Got"
		                            << pixmap.width << "x" << pixmap.height;
	} else if (rowstride < rowBytes) {
		qCWarning(logNotifications) << "Unable to parse pixmap as rowstride is incorrect. Got"
		                            << rowstride << "expected at least" << rowBytes;
	} else if (auto size = static_cast<qsizetype>(rowstride) * (pixmap.height - 1) + rowBytes;
	           pixmap.data.size() < size)
	{
		// The last row does not have to be padded to the rowstride.
		qCWarning(logNotifications) << "Unable to parse pixmap as it has too little data. Got"
		                            << pixmap.data.size() << "bytes, expected at least" << size;
	} else {
		valid = true;
	}

	if (!valid) {
		pixmap.data.clear();
	} else if (rowstride != rowBytes) {
		// Drop the row padding, as createImage() and operator<< expect packed rows.
		QByteArray packed;
		packed.reserve(rowBytes * pixmap.height);

		for (qsizetype y = 0; y != pixmap.height; y++) {
			packed.append(QByteArrayView(pixmap.data).sliced(y * rowstride, rowBytes));
		}

		pixmap.data = packed;
	}

	return argument;
}

const QDBusArgument& operator<<(QDBusArgument& argument, const DBusNotificationImage& pixmap) {
	argument.beginStructure();
	argument << pixmap.width;
	argument << pixmap.height;
	argument << pixmap.width * (pixmap.hasAlpha ? 4 : 3);
	argument << pixmap.hasAlpha;
	argument << 8;
	argument << (pixmap.hasAlpha ? 4 : 3);
	argument << pixmap.data;
	argument.endStructure();
	return argument;
}

QImage
NotificationImage::requestImage(const QString& /*unused*/, QSize* size, const QSize& /*unused*/) {
	auto image = this->image.createImage();

	if (size != nullptr) *size = image.size();
	return image;
}

} // namespace qs::service::notifications
