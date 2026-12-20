// SPDX-License-Identifier: GPL-3.0-only

#include "instancesocket.h"

#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>

#include <chrono>
#include <cstring>
#include <future>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <vector>

// forwardCaptureRequest() waits for the listener's answer, so the client runs
// on its own thread while the test plays the listener.
static std::future<bool> forwardLater(const std::string &path) {
  return std::async(std::launch::async,
                    [path] { return forwardCaptureRequest(path); });
}

// Drains until the expected number of requests arrived or two seconds pass.
static int takeWithin(int listener, int expected) {
  int taken = 0;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (taken < expected && std::chrono::steady_clock::now() < deadline) {
    pollfd ready{listener, POLLIN, 0};
    poll(&ready, 1, 50);
    taken += takeCaptureRequests(listener);
  }
  return taken;
}

class InstanceSocketTest : public QObject {
  Q_OBJECT
private slots:
  void socketPathFollowsRuntimeDir() {
    qputenv("XDG_RUNTIME_DIR", "/run/user/4242");
    QCOMPARE(instanceSocketPath(), std::string("/run/user/4242/snipmark.sock"));
    qunsetenv("XDG_RUNTIME_DIR");
    QVERIFY(instanceSocketPath().empty());
  }

  void listensForwardsAndRefusesSecondListener() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const std::string path = dir.filePath(QStringLiteral("listener.sock")).toStdString();
    QVERIFY(!forwardCaptureRequest(path));

    int listener = -1;
    int lock = -1;
    std::string error;
    QCOMPARE(listenForCaptureRequests(path, &listener, &lock, &error),
             ListenResult::Listening);
    struct stat info;
    QCOMPARE(stat(path.c_str(), &info), 0);
    QCOMPARE(info.st_mode & 0777, mode_t(0600));

    int second = -1;
    int secondLock = -1;
    QCOMPARE(listenForCaptureRequests(path, &second, &secondLock, &error),
             ListenResult::AlreadyRunning);
    QCOMPARE(second, -1);
    QCOMPARE(secondLock, -1);

    auto firstRequest = forwardLater(path);
    auto secondRequest = forwardLater(path);
    QCOMPARE(takeWithin(listener, 2), 2);
    QVERIFY(firstRequest.get());
    QVERIFY(secondRequest.get());
    QCOMPARE(takeCaptureRequests(listener), 0);
    close(listener);
    close(lock);
  }

  // A listener that exits before accepting leaves the request unanswered, and
  // the client must then capture itself rather than report success.
  void unansweredRequestFallsBack() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const std::string path = dir.filePath(QStringLiteral("listener.sock")).toStdString();
    int listener = -1;
    int lock = -1;
    std::string error;
    QCOMPARE(listenForCaptureRequests(path, &listener, &lock, &error),
             ListenResult::Listening);
    auto pending = forwardLater(path);
    pollfd queued{listener, POLLIN, 0};
    QCOMPARE(poll(&queued, 1, 2000), 1);
    close(listener);
    close(lock);
    QVERIFY(!pending.get());
  }

  // A client that gave up waiting has captured by itself, so the listener must
  // not serve its request when it finally reads it.
  void withdrawnRequestIsNotServed() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const std::string path = dir.filePath(QStringLiteral("listener.sock")).toStdString();
    int listener = -1;
    int lock = -1;
    std::string error;
    QCOMPARE(listenForCaptureRequests(path, &listener, &lock, &error),
             ListenResult::Listening);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path.c_str());
    const int client = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    QCOMPARE(::connect(client, reinterpret_cast<const sockaddr *>(&address), sizeof address), 0);
    QCOMPARE(send(client, "capture\n", 8, MSG_NOSIGNAL), ssize_t(8));
    close(client);
    QCOMPARE(takeCaptureRequests(listener), 0);
    close(listener);
    close(lock);
  }

  // A live socket owned by another process must be left alone, and the
  // probe that finds it must not count as a capture.
  void probeOfAHeldSocketIsNoRequest() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const std::string path = dir.filePath(QStringLiteral("listener.sock")).toStdString();
    const int held = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path.c_str());
    QCOMPARE(bind(held, reinterpret_cast<const sockaddr *>(&address), sizeof address), 0);
    QCOMPARE(listen(held, 8), 0);

    int listener = -1;
    int lock = -1;
    std::string error;
    QCOMPARE(listenForCaptureRequests(path, &listener, &lock, &error),
             ListenResult::AlreadyRunning);
    QCOMPARE(takeCaptureRequests(held), 0);

    // Neither a wrong message nor a client that stalls counts.
    const int other = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    QCOMPARE(::connect(other, reinterpret_cast<const sockaddr *>(&address), sizeof address), 0);
    QCOMPARE(send(other, "probe\n", 6, MSG_NOSIGNAL), ssize_t(6));
    const int stalled = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    QCOMPARE(::connect(stalled, reinterpret_cast<const sockaddr *>(&address), sizeof address), 0);
    QCOMPARE(send(stalled, "cap", 3, MSG_NOSIGNAL), ssize_t(3));
    auto request = forwardLater(path);
    QCOMPARE(takeWithin(held, 1), 1);
    QVERIFY(request.get());
    close(other);
    close(stalled);
    close(held);
  }

  // A listener stuck before accepting fills its backlog. New clients must fall
  // back at once instead of blocking in connect(), and a starting listener must
  // still treat the busy socket as taken.
  void fullBacklogFallsBackAndIsNotStolen() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const std::string path = dir.filePath(QStringLiteral("listener.sock")).toStdString();
    const int stuck = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path.c_str());
    QCOMPARE(bind(stuck, reinterpret_cast<const sockaddr *>(&address), sizeof address), 0);
    QCOMPARE(listen(stuck, 1), 0);
    std::vector<int> queued;
    for (int i = 0; i < 16; ++i) {
      const int client = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
      if (::connect(client, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0) {
        close(client);
        break;
      }
      queued.push_back(client);
    }
    QVERIFY(queued.size() < 16);

    const auto started = std::chrono::steady_clock::now();
    QVERIFY(!forwardCaptureRequest(path));
    QVERIFY(std::chrono::steady_clock::now() - started < std::chrono::seconds(1));
    int listener = -1;
    int lock = -1;
    std::string error;
    QCOMPARE(listenForCaptureRequests(path, &listener, &lock, &error),
             ListenResult::AlreadyRunning);
    struct stat info;
    QCOMPARE(stat(path.c_str(), &info), 0);
    for (const int client : queued)
      close(client);
    close(stuck);
  }

  void replacesStaleSocketButNotOtherFiles() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const std::string path = dir.filePath(QStringLiteral("listener.sock")).toStdString();
    int listener = -1;
    int lock = -1;
    std::string error;
    QCOMPARE(listenForCaptureRequests(path, &listener, &lock, &error),
             ListenResult::Listening);
    // A crashed listener leaves its socket file behind; the kernel drops its lock.
    close(listener);
    close(lock);
    QVERIFY(!forwardCaptureRequest(path));
    QCOMPARE(listenForCaptureRequests(path, &listener, &lock, &error),
             ListenResult::Listening);
    auto request = forwardLater(path);
    QCOMPARE(takeWithin(listener, 1), 1);
    QVERIFY(request.get());
    close(listener);
    close(lock);

    const QString other = dir.filePath(QStringLiteral("notes.txt"));
    QFile file(other);
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write("keep") == 4);
    file.close();
    QCOMPARE(listenForCaptureRequests(other.toStdString(), &listener, &lock, &error),
             ListenResult::Failed);
    QVERIFY(QFile::exists(other));
  }
};

int main(int argc, char **argv) {
  QGuiApplication app(argc, argv);
  InstanceSocketTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "instancesocket.moc"
