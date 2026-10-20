// Copyright (C) 2023 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
#ifndef SERVER_PROC_RUNNER_H
#define SERVER_PROC_RUNNER_H

#include <QDeadlineTimer>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QTimer>

#include <chrono>
#include <memory>

class ServerProcRunner : public QObject
{
    constexpr static auto waitForServerLatency = std::chrono::milliseconds(30000);

public:
    ServerProcRunner(const QString &serverPath) : serverPath(serverPath) { start(); }
    ~ServerProcRunner() override { stop(); }

    void restart()
    {
        stop();
        start();
    }

    QProcess::ProcessState state() const
    {
        return serverProc ? serverProc->state() : QProcess::ProcessState::NotRunning;
    }

private:
    void start()
    {
        if (serverPath.isEmpty()) {
            qFatal("testserver binary is missing.");
            return;
        }
        serverProc = std::make_unique<QProcess>();
        serverProc->setReadChannel(QProcess::StandardError);

        QObject::connect(serverProc.get(), &QProcess::readyReadStandardOutput, this,
                         [this] { qInfo().noquote() << serverProc->readAllStandardOutput(); });

        serverProc->setProgram(serverPath);
        serverProc->setWorkingDirectory(QFileInfo(serverPath).dir().absolutePath());
        serverProc->setArguments({ "--latency", QString::number(QT_GRPC_TEST_MESSAGE_LATENCY) });
        serverProc->start();
        if (!serverProc->waitForStarted(waitForServerLatency.count())) {
            qFatal().noquote() << "Failed to start the testserver" << serverPath << "-"
                               << serverProc->errorString();
            return;
        }

        // gRPC may log before the server reports readiness, and qt-testrunner reruns pass a
        // QT_MESSAGE_PATTERN that prefixes the server's own message.
        QByteArray serverData;
        QDeadlineTimer deadline(waitForServerLatency);
        while (!serverData.contains("Server listening")) {
            if (!serverProc->waitForReadyRead(int(deadline.remainingTime()))) {
                serverData += serverProc->readAllStandardError();
                QString status;
                QDebug(&status) << serverProc->state() << serverProc->exitStatus()
                                << serverProc->exitCode() << serverProc->errorString();
                // qFatal() would orphan the server, which then holds the ports for later tests.
                serverProc->kill();
                serverProc->waitForFinished();
                qFatal().noquote() << "Testserver not ready" << serverPath << status << "\n"
                                   << serverData;
                return;
            }
            serverData += serverProc->readAllStandardError();
        }

        QObject::connect(serverProc.get(), &QProcess::readyReadStandardError, this,
                         [this] { qWarning().noquote() << serverProc->readAllStandardError(); });
        QObject::connect(serverProc.get(), &QProcess::finished, this,
                         [this](int exitCode, QProcess::ExitStatus exitStatus) {
                             qWarning().noquote() << "Testserver exited unexpectedly" << serverPath
                                                  << "-" << exitStatus << "with code" << exitCode;
                         });
        qInfo() << "Testserver started" << serverPath;
    }

    void stop()
    {
        if (serverProc && serverProc->state() == QProcess::ProcessState::Running) {
            QObject::disconnect(serverProc.get(), &QProcess::finished, this, nullptr);
            serverProc->kill();
            if (!serverProc->waitForFinished(waitForServerLatency.count())) {
                qFatal() << "Failed to stop the testserver" << serverPath
                         << "state:" << serverProc->state();
                return;
            }
        }
        qInfo() << "Testserver stopped" << serverPath;
    }

    const QString serverPath;
    std::unique_ptr<QProcess> serverProc;
};

#endif // SERVER_PROC_RUNNER_H
