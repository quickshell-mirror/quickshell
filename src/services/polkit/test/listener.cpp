#include "listener.hpp"
#include <utility>

#include <qcontainerfwd.h>
#include <qlist.h>
#include <qstring.h>
#include <qtest.h>
#include <qtestcase.h>
#include <qtmetamacros.h>
#include <unistd.h>

#define POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE
// This causes a problem with variables of the name.
#undef signals
#include <glib-object.h>
#include <glib.h>
#include <polkit/polkit.h>
#include <polkitagent/polkitagent.h>
#define signals Q_SIGNALS

#include "../listener.hpp"

using qs::service::polkit::AuthRequest;
using qs::service::polkit::ListenerCb;

namespace {
// Keeps the request the listener hands over, in place of the agent.
class RecordingCb: public ListenerCb {
public:
	void registerComplete(bool /*unused*/) override {}
	void initiateAuthentication(AuthRequest* request) override { this->request = request; }
	void cancelAuthentication(AuthRequest* /*unused*/) override {}

	AuthRequest* request = nullptr;
};

using Details = QList<std::pair<QString, QString>>;
} // namespace

void TestPolkitListener::details_data() {
	QTest::addColumn<bool>("hasDetails");
	QTest::addColumn<Details>("given");
	QTest::addColumn<QVariantMap>("expected");

	QTest::addRow("no details object") << false << Details() << QVariantMap();
	QTest::addRow("no keys") << true << Details() << QVariantMap();

	QTest::addRow("one key") << true << Details {{"polkit.caller-pid", "4242"}}
	                         << QVariantMap {{"polkit.caller-pid", "4242"}};

	QTest::addRow(
	    "several keys"
	) << true
	  << Details {{"polkit.caller-pid", "4242"}, {"polkit.subject-pid", "17"}, {"program", "/usr/bin/true"}}
	  << QVariantMap {
	         {"polkit.caller-pid", "4242"},
	         {"polkit.subject-pid", "17"},
	         {"program", "/usr/bin/true"},
	     };

	QTest::addRow("empty value") << true << Details {{"key", ""}} << QVariantMap {{"key", ""}};

	QTest::addRow("text outside ascii") << true << Details {{"cl\u00e9", "\u65e5\u672c"}}
	                                    << QVariantMap {{"cl\u00e9", "\u65e5\u672c"}};
}

void TestPolkitListener::details() {
	QFETCH(const bool, hasDetails);
	QFETCH(const Details, given);
	QFETCH(const QVariantMap, expected);

	RecordingCb cb;
	auto* agent = qs_polkit_agent_new(&cb);

	auto* details = hasDetails ? polkit_details_new() : nullptr;
	for (const auto& [key, value]: given) {
		polkit_details_insert(details, key.toUtf8().constData(), value.toUtf8().constData());
	}

	// PolKit refuses a request without identities.
	auto* identities = g_list_append(nullptr, polkit_unix_user_new(static_cast<gint>(getuid())));

	polkit_agent_listener_initiate_authentication(
	    POLKIT_AGENT_LISTENER(agent),
	    "org.quickshell.test",
	    "message",
	    "icon",
	    details,
	    "cookie",
	    identities,
	    nullptr,
	    nullptr,
	    nullptr
	);

	g_list_free_full(identities, g_object_unref);

	QVERIFY(cb.request != nullptr);
	QCOMPARE(cb.request->details, expected);
	QCOMPARE(cb.request->cookie, "cookie");

	g_object_unref(cb.request->task);
	delete cb.request;
	if (details != nullptr) g_object_unref(details);
	g_object_unref(agent);
}

QTEST_GUILESS_MAIN(TestPolkitListener);
