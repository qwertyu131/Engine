// The microphone permission of Android (plan F17 Task 14) with a scripted system, on every platform. No Java here; the calls of the
// system run in the app on the emulator (scripts/ci/android_app.py).
#include <doctest/doctest.h>

#include "audio/system/PermissionAndroid.h"

#include <memory>

using namespace eng::audio;

namespace {

struct Phone { // what the scripted system says, and what it was asked
    bool granted = false;
    bool refusedBefore = false;
    bool canAsk = true;
    int asks = 0;
};
class ScriptedSystem final : public AndroidSystem {
public:
    explicit ScriptedSystem(Phone& phone) : phone_(phone) {}
    bool granted() override { return phone_.granted; }
    bool refusedBefore() override { return phone_.refusedBefore; }
    bool ask() override {
        ++phone_.asks;
        return phone_.canAsk;
    }

private:
    Phone& phone_;
};

struct AndroidCase {
    Phone phone;
    AndroidPermission permission{std::make_unique<ScriptedSystem>(phone)};
    AndroidCase() { AndroidPermission::result(1); } // forgets the answer of the case before
};

} // namespace

TEST_SUITE_BEGIN("audio.device");

TEST_CASE("Android: nobody was asked") {
    AndroidCase a;
    CHECK(a.permission.state() == MicPermission::NotAsked);
    CHECK(a.phone.asks == 0); // the state shows no question
}

TEST_CASE("Android: the user allows it") {
    AndroidCase a;
    a.permission.request();
    CHECK(a.phone.asks == 1);
    CHECK(a.permission.state() == MicPermission::NotAsked); // the question is on the screen
    a.permission.request();
    CHECK(a.phone.asks == 1); // not a second one over it
    a.phone.granted = true;
    AndroidPermission::result(1);
    CHECK(a.permission.state() == MicPermission::Granted);
    a.permission.request();
    CHECK(a.phone.asks == 1);
}

TEST_CASE("Android: the user refuses, and allows it later") {
    AndroidCase a;
    a.permission.request();
    AndroidPermission::result(0);
    CHECK(a.permission.state() == MicPermission::Denied);
    SUBCASE("when asked again") {
        a.permission.request();
        CHECK(a.phone.asks == 2);
        CHECK(a.permission.state() == MicPermission::NotAsked); // not the old answer while the question is open
        a.phone.granted = true;
        AndroidPermission::result(1);
    }
    SUBCASE("in the settings") {
        a.phone.granted = true;
    }
    CHECK(a.permission.state() == MicPermission::Granted);
}

TEST_CASE("Android: a refusal of an earlier run, which the system remembers") {
    AndroidCase a;
    a.phone.refusedBefore = true;
    CHECK(a.permission.state() == MicPermission::Denied);
    a.permission.request();
    CHECK(a.phone.asks == 1);
    CHECK(a.permission.state() == MicPermission::NotAsked);
    AndroidPermission::result(0);
    CHECK(a.permission.state() == MicPermission::Denied);
}

TEST_CASE("Android: the system drops the question") {
    AndroidCase a;
    a.permission.request();
    AndroidPermission::result(-1);
    CHECK(a.permission.state() == MicPermission::NotAsked);
    a.permission.request();
    CHECK(a.phone.asks == 2);
}

TEST_CASE("Android: the question cannot be shown") {
    AndroidCase a;
    a.phone.canAsk = false;
    a.permission.request();
    CHECK(a.permission.state() == MicPermission::Denied); // an answer: nobody waits for one that does not come
}

TEST_CASE("Android: an Activity that went away with its question does not block the next one") {
    AndroidCase a;
    a.permission.request();
    Phone phone;
    AndroidPermission next{std::make_unique<ScriptedSystem>(phone)};
    CHECK(next.state() == MicPermission::NotAsked);
    next.request();
    CHECK(phone.asks == 1);
}

TEST_SUITE_END();
