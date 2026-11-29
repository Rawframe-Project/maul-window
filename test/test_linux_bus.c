// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The bus's pump (linux_bus.h) against a session bus of the test's own
// (linux_bus_fake.h), counting the reads and writes it asks of libdbus:
// - pumps with nothing to read, write or dispatch leave libdbus alone,
//   as an idle frame's do;
// - a call queued is written by the next pump, and its answer, which
//   the bus sends later, is read by a pump and completes the call;
// - then pumps leave libdbus alone again;
// - a pump that waits always reads and writes.
// Skipped (exit status 77) without dbus-daemon or libdbus-1; a bus that
// cannot start fails it.

#include "linux_bus.h"
#include "linux_bus_fake.h"
#include "monotonic.h"
#include "test_harness.h"

#define IDLE_PUMPS  1000
#define DEADLINE_NS 5000000000u

static mwinDBusBool (*s_readWrite)(DBusConnection* connection, int timeoutMs);
static int s_reads;

static mwinDBusBool CountedReadWrite(DBusConnection* connection, int timeoutMs)
{
    s_reads += 1;
    return s_readWrite(connection, timeoutMs);
}

// The reads and writes a number of pumps that wait for nothing ask.
static int ReadsOf(mwinLinuxBus* bus, int pumps)
{
    s_reads = 0;
    for (int i = 0; i < pumps; i++)
    {
        mwinBusPump(bus, 0);
    }
    return s_reads;
}

static void Run(void)
{
    mwinLinuxBus bus = {0};
    CHECK(mwinBusConnect(&bus) && bus.watched, "connected, with the connection's socket");
    if (bus.connection == nullptr)
    {
        return;
    }
    s_readWrite = bus.api.readWrite;
    bus.api.readWrite = CountedReadWrite;
    // What the bus sent on connecting, read and dispatched.
    mwinBusPump(&bus, 100);
    CHECK(s_reads == 1, "a pump that waits reads and writes");
    CHECK(ReadsOf(&bus, IDLE_PUMPS) == 0, "pumps with nothing to do leave libdbus alone");
    DBusMessage* ask = mwinBusMethod(&bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                     "org.freedesktop.DBus", "GetId");
    mwinBusCall call = {0};
    CHECK(ask != nullptr && mwinBusQueue(&bus, ask, &call, mwinMonotonicNow()), "a call queued");
    CHECK(ReadsOf(&bus, 1) == 1, "the next pump writes it");
    DBusMessage* reply = nullptr;
    bool failed = false;
    uint64_t deadlineNs = mwinMonotonicNow() + DEADLINE_NS;
    while (reply == nullptr && !failed && mwinMonotonicNow() < deadlineNs)
    {
        mwinBusPump(&bus, 0);
        reply = mwinBusAnswer(&bus, &call, mwinMonotonicNow(), &failed);
    }
    CHECK(reply != nullptr && !failed, "its answer read by a pump, and the call complete");
    if (reply != nullptr)
    {
        bus.api.unrefMessage(reply);
    }
    mwinBusDrop(&bus, &call);
    CHECK(ReadsOf(&bus, IDLE_PUMPS) == 0, "then pumps leave libdbus alone again");
    bus.api.readWrite = s_readWrite;
    mwinBusClose(&bus);
}

static char s_directory[] = "/tmp/mwin-bus-XXXXXX";

int main(void)
{
    static FakeBus fake;
    if (mkdtemp(s_directory) == nullptr)
    {
        perror("FAIL: mkdtemp");
        return 1;
    }
    int status = 0;
    FakeStarted started = FakeStart(&fake, s_directory);
    if (started != fakeRunning)
    {
        status = FakeNotRunning(&fake, started);
    }
    else
    {
        Run();
        status = s_failures == 0 ? 0 : 1;
    }
    FakeStop(&fake);
    FakeClean(s_directory);
    (void)rmdir(s_directory);
    return status;
}
