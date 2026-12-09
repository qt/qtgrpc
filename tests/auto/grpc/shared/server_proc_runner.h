// Copyright (C) 2023 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
#ifndef SERVER_PROC_RUNNER_H
#define SERVER_PROC_RUNNER_H

#include <message_latency_defs.h>

#include <QAbstractEventDispatcher>
#include <QDeadlineTimer>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QThread>
#include <QTimer>

#include <chrono>
#include <memory>

class ServerProcRunner : public QObject
{
    constexpr static auto waitForServerLatency = std::chrono::milliseconds(30000);

public:
    explicit ServerProcRunner(const QString &serverPath, bool autoStart = true)
        : serverPath(serverPath)
    {
        if (autoStart)
            start();
    }
    ~ServerProcRunner() override { stop(); }

    void start()
    {
        if (serverProc) {
            if (serverProc->state() == QProcess::ProcessState::Running)
                return;
            stop();
        }
        if (serverPath.isEmpty()) {
            qFatal("testserver binary is missing.");
            return;
        }
        if (!QAbstractEventDispatcher::instance(QThread::currentThread())) {
            qWarning("ServerProcRunner started without an event dispatcher; "
                     "async process output and exit notifications will not be delivered.");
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
            const QString details = formatFailureDetails(serverProc->readAllStandardError(),
                                                         serverProc->readAllStandardOutput());
            qFatal().noquote() << "Failed to start the testserver" << serverPath << "-" << details;
            return;
        }

        // gRPC may log before the server reports readiness, and qt-testrunner reruns pass a
        // QT_MESSAGE_PATTERN that prefixes the server's own message.
        QByteArray stderrData;
        QByteArray stdoutData;
        QDeadlineTimer deadline(waitForServerLatency);
        while (!stderrData.contains("Server listening")) {
            const qint64 remaining = deadline.remainingTime();
            if (remaining <= 0 || !serverProc->waitForReadyRead(int(remaining))) {
                stderrData += serverProc->readAllStandardError();
                stdoutData += serverProc->readAllStandardOutput();
                if (stderrData.contains("Server listening")
                    && serverProc->state() == QProcess::ProcessState::Running) {
                    break;
                }
                const QString details = formatFailureDetails(stderrData, stdoutData);
                // qFatal() would orphan the server, which then holds the ports for later tests.
                serverProc->kill();
                serverProc->waitForFinished();
                qFatal().noquote() << "Testserver not ready" << serverPath << details;
                return;
            }
            stderrData += serverProc->readAllStandardError();
            stdoutData += serverProc->readAllStandardOutput();
        }

        if (!stdoutData.isEmpty())
            qInfo().noquote() << stdoutData.trimmed();
        for (const QByteArray &line : stderrData.split('\n')) {
            const QByteArray trimmed = line.trimmed();
            if (!trimmed.isEmpty() && !trimmed.contains("Server listening"))
                qWarning().noquote() << trimmed;
        }

        QObject::connect(serverProc.get(), &QProcess::readyReadStandardError, this,
                         [this] { qWarning().noquote() << serverProc->readAllStandardError(); });
        QObject::connect(serverProc.get(), &QProcess::finished, this,
                         [this](int exitCode, QProcess::ExitStatus exitStatus) {
                             const QByteArray remainingErr = serverProc->readAllStandardError();
                             const QByteArray remainingOut = serverProc->readAllStandardOutput();
                             qWarning().noquote()
                                 << "Testserver exited unexpectedly" << serverPath
                                 << "- exitStatus:" << exitStatus << "exitCode:" << exitCode
                                 << remainingErr << remainingOut;
                         });
        qInfo() << "Testserver started" << serverPath;
    }

    void stop()
    {
        if (!serverProc)
            return;
        if (serverProc->state() == QProcess::ProcessState::Running) {
            QObject::disconnect(serverProc.get(), &QProcess::finished, this, nullptr);
            serverProc->kill();
            if (!serverProc->waitForFinished(waitForServerLatency.count())) {
                qFatal() << "Failed to stop the testserver" << serverPath
                         << "state:" << serverProc->state();
                return;
            }
            qInfo() << "Testserver stopped" << serverPath;
        } else {
            const QString details = formatFailureDetails(serverProc->readAllStandardError(),
                                                         serverProc->readAllStandardOutput());
            qWarning().noquote() << "Testserver already exited" << serverPath << details;
        }
        serverProc.reset();
    }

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
    QString formatFailureDetails(const QByteArray &stderrData, const QByteArray &stdoutData) const
    {
        QString details;
        QDebug dbg(&details);
        dbg.noquote().nospace();
        dbg << "state: " << serverProc->state() << " error: " << serverProc->error() << " ("
            << serverProc->errorString() << ")";
        if (serverProc->state() == QProcess::NotRunning) {
            dbg << " exitStatus: " << serverProc->exitStatus()
                << " exitCode: " << serverProc->exitCode();
        }
        if (!stderrData.isEmpty())
            dbg << "\nstderr:\n" << stderrData.trimmed();
        if (!stdoutData.isEmpty())
            dbg << "\nstdout:\n" << stdoutData.trimmed();
        return details;
    }

    const QString serverPath;
    std::unique_ptr<QProcess> serverProc;
};

#endif // SERVER_PROC_RUNNER_H
