#include "session_lock.hpp"

#include <private/qwaylanddisplay_p.h>
#include <qlogging.h>
#include <qobject.h>
#include <qwindow.h>

#ifdef QT_DBUS_LIB
#include <qdbusconnection.h>
#include <qdbuserror.h>
#include <qdbusextratypes.h>
#include <qdbusmessage.h>
#include <qdbuspendingcall.h>
#include <qdbuspendingreply.h>
#include <qtenvironmentvariables.h>
#endif

#include "lock.hpp"
#include "manager.hpp"
#include "shell_integration.hpp"
#include "surface.hpp"

namespace {
QSWaylandSessionLockManager* manager() {
	static QSWaylandSessionLockManager* manager = nullptr; // NOLINT

	if (manager == nullptr) {
		manager = new QSWaylandSessionLockManager();
	}

	return manager;
}

#ifdef QT_DBUS_LIB
void setHint(const QString& path, bool locked) {
	auto message = QDBusMessage::createMethodCall(
	    "org.freedesktop.login1", path, "org.freedesktop.login1.Session", "SetLockedHint"
	);
	message << locked;
	if (!QDBusConnection::systemBus().send(message)) qWarning() << "Failed to send SetLockedHint.";
}

// The lookup and its result belong to one lock, even across a shell reload.
class LockedHint: public QObject {
public:
	explicit LockedHint(QSWaylandSessionLock* lock): QObject(lock) {
		QObject::connect(lock, &QSWaylandSessionLock::compositorLocked, this, [this, lock]() {
			this->resolveSession(lock);
		});

		QObject::connect(lock, &QSWaylandSessionLock::unlocked, this, [this]() {
			if (!this->path.isEmpty()) setHint(this->path, false);
		});
	}

private:
	void resolveSession(QSWaylandSessionLock* lock) {
		auto id = qEnvironmentVariable("XDG_SESSION_ID");
		if (id.isEmpty()) {
			qWarning() << "Cannot set LockedHint without XDG_SESSION_ID.";
			return;
		}

		auto message = QDBusMessage::createMethodCall(
		    "org.freedesktop.login1",
		    "/org/freedesktop/login1",
		    "org.freedesktop.login1.Manager",
		    "GetSession"
		);
		message << id;
		auto* call = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
		QObject::connect(call, &QDBusPendingCallWatcher::finished, this, [this, lock, call]() {
			const QDBusPendingReply<QDBusObjectPath> reply = *call;
			call->deleteLater();
			if (!lock->hasCompositorLock()) return;
			if (reply.isError()) {
				qWarning() << "Cannot resolve logind session:" << reply.error().message();
				return;
			}

			this->path = reply.value().path();
			setHint(this->path, true);
		});
	}

	QString path;
};
#endif
} // namespace

bool SessionLockManager::lockAvailable() { return manager()->isActive(); }

bool SessionLockManager::lock(bool setLockedHint) {
	if (this->isLocked()) return true;
	if (SessionLockManager::sessionLocked()) return false;
	this->mLock = manager()->acquireLock();
	this->mLock->setParent(this);

	if (setLockedHint) {
#ifdef QT_DBUS_LIB
		new LockedHint(this->mLock);
#else
		qWarning() << "Setting LockedHint requires D-Bus support.";
#endif
	}

	// clang-format off
	QObject::connect(this->mLock, &QSWaylandSessionLock::compositorLocked, this, &SessionLockManager::locked);
	QObject::connect(this->mLock, &QSWaylandSessionLock::unlocked, this, &SessionLockManager::unlocked);
	// clang-format on
	return true;
}

bool SessionLockManager::unlock() {
	if (!this->isLocked()) return false;
	this->mLock->unlock();
	auto* lock = this->mLock;
	this->mLock = nullptr;
	delete lock;
	return true;
}

bool SessionLockManager::isLocked() const { return this->mLock != nullptr; }
bool SessionLockManager::sessionLocked() { return manager()->isLocked(); }
bool SessionLockManager::isSecure() { return manager()->isSecure(); }

LockWindowExtension::~LockWindowExtension() {
	if (this->surface != nullptr) {
		this->surface->setExtension(nullptr);
	}
}

LockWindowExtension* LockWindowExtension::get(QWindow* window) {
	auto v = window->property("sessionlock_ext");

	if (v.canConvert<LockWindowExtension*>()) {
		return v.value<LockWindowExtension*>();
	} else {
		return nullptr;
	}
}

bool LockWindowExtension::isAttached() const { return this->surface != nullptr; }

bool LockWindowExtension::attach(QWindow* window, SessionLockManager* manager) {
	if (this->surface != nullptr)
		qFatal() << "Cannot change the attached window of a LockWindowExtension";

	auto* current = LockWindowExtension::get(window);
	QtWaylandClient::QWaylandWindow* waylandWindow = nullptr;

	if (current != nullptr) {
		current->surface->setExtension(this);
	} else {
		// Qt appears to be resetting the window's screen on creation on some systems. This works around it.
		auto* screen = window->screen();
		window->create();
		window->setScreen(screen);

		waylandWindow = dynamic_cast<QtWaylandClient::QWaylandWindow*>(window->handle());
		if (waylandWindow == nullptr) {
			qWarning() << window << "is not a wayland window. Cannot create lock surface.";
			return false;
		}

		static QSWaylandSessionLockIntegration* lockIntegration = nullptr; // NOLINT
		if (lockIntegration == nullptr) {
			lockIntegration = new QSWaylandSessionLockIntegration();
			if (!lockIntegration->initialize(waylandWindow->display())) {
				delete lockIntegration;
				lockIntegration = nullptr;
				qWarning() << "Failed to initialize lockscreen integration";
			}
		}

		waylandWindow->setShellIntegration(lockIntegration);
	}

	this->setParent(window);
	window->setProperty("sessionlock_ext", QVariant::fromValue(this));
	this->lock = manager->mLock;

	if (waylandWindow != nullptr) {
		this->surface = new QSWaylandSessionLockSurface(waylandWindow);
		if (this->immediatelyVisible) this->surface->setVisible();
	}

	return true;
}

void LockWindowExtension::setVisible() {
	if (this->surface == nullptr) this->immediatelyVisible = true;
	else this->surface->setVisible();
}
