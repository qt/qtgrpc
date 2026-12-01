// Copyright (C) 2022 The Qt Company Ltd.
// Copyright (C) 2019 Alexey Edelev <semlanik@gmail.com>
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

#ifndef QPROTOBUFSELFCHECKITERATOR_P_H
#define QPROTOBUFSELFCHECKITERATOR_P_H

//
//  W A R N I N G
//  -------------
//
// This file is not part of the Qt API.  It exists purely as an
// implementation detail.  This header file may change from version to
// version without notice, or even be removed.
//
// We mean it.
//

#include <QtProtobuf/qtprotobufexports.h>

#include <QtCore/qnumeric.h>
#include <QtCore/qbytearray.h>

#include <iterator>

QT_BEGIN_NAMESPACE

class QProtobufSelfcheckIterator
{
public:
    using difference_type = QByteArray::difference_type;
    using iterator_category = std::random_access_iterator_tag;
    using value_type = QByteArray::value_type;
    using pointer = QByteArray::pointer;
    using reference = QByteArray::reference;

    QProtobufSelfcheckIterator() = default;

    static QProtobufSelfcheckIterator fromView(QByteArrayView container)
    {
        QProtobufSelfcheckIterator iter(container);
        return iter;
    }

    QProtobufSelfcheckIterator(const QProtobufSelfcheckIterator &other) = default;
    QProtobufSelfcheckIterator &operator=(const QProtobufSelfcheckIterator &other) = default;

    explicit operator QByteArray::const_iterator() const { return m_it; }

    char operator*() const
    {
        // The end position is valid, but there is no byte to read there.
        Q_ASSERT(bytesLeft() > 0);
        return *m_it;
    }

    // The iterator is valid if no move failed and it points into the container
    // or to its end. A valid iterator at the end can't be dereferenced, see
    // isAtEnd(). The iterator can't be moved out of the container, so the
    // range check is an invariant of the class.
    bool isValid() const noexcept
    {
        return !m_hasFailed && m_containerBegin <= m_it && m_it <= m_containerEnd;
    }
    bool isAtBegin() const noexcept { return m_it == m_containerBegin; }
    bool isAtEnd() const noexcept { return m_it == m_containerEnd; }

    // A move out of the container is never done. The iterator stays where it
    // was, a warning is printed and hasFailed() becomes true.
    QProtobufSelfcheckIterator &operator++() noexcept
    {
        if (!isValid() || isAtEnd()) {
            fail();
            return *this;
        }
        ++m_it;
        return *this;
    }

    QProtobufSelfcheckIterator operator++(int) noexcept
    {
        QProtobufSelfcheckIterator old(*this);
        operator++();
        return old;
    }

    QProtobufSelfcheckIterator &operator--() noexcept
    {
        if (!isValid() || isAtBegin()) {
            fail();
            return *this;
        }

        --m_it;
        return *this;
    }

    QProtobufSelfcheckIterator operator--(int) noexcept
    {
        QProtobufSelfcheckIterator old(*this);
        operator--();
        return old;
    }

    // A move by a count out of the container is not done: the iterator stays
    // where it was, a warning is printed and hasFailed() becomes true. When the
    // count comes from the input, the callers should check it against
    // bytesLeft() first, to report the right error.
    QProtobufSelfcheckIterator &operator+=(qsizetype count) noexcept
    {
        // Check the distance before moving: the pointer arithmetic outside of
        // the container is undefined.
        if (!isValid()
            || count > std::distance(m_it, m_containerEnd)
            || count < -std::distance(m_containerBegin, m_it)) {
            fail();
            return *this;
        }
        m_it += count;
        return *this;
    }

    // See operator+=().
    QProtobufSelfcheckIterator &operator-=(qsizetype count) noexcept
    {
        if (!isValid()
            || count > std::distance(m_containerBegin, m_it)
            || count < -std::distance(m_it, m_containerEnd)) {
            fail();
            return *this;
        }
        m_it -= count;
        return *this;
    }

    const char *data() const { return m_it; }
    qsizetype bytesLeft() const { return isValid() ? std::distance(m_it, m_containerEnd) : 0; }
    bool hasFailed() const { return m_hasFailed; }

private:
    explicit QProtobufSelfcheckIterator(QByteArrayView container)
        : m_containerBegin(container.begin()), m_containerEnd(container.end()),
          m_it(container.begin()), m_hasFailed(false)
    {
    }

    // The iteration error: the iterator stays where it was, the failure is
    // remembered and can be checked with hasFailed().
    void fail() noexcept
    {
        m_hasFailed = true;
        qWarning("Deserialization failed: Unexpected end of data.");
    }

    friend bool operator==(const QProtobufSelfcheckIterator &lhs,
                           const QProtobufSelfcheckIterator &rhs) noexcept
    {
        Q_ASSERT(lhs.m_containerBegin == rhs.m_containerBegin);
        Q_ASSERT(lhs.m_containerEnd == rhs.m_containerEnd);
        return lhs.m_it == rhs.m_it;
    }
    friend bool operator!=(const QProtobufSelfcheckIterator &lhs,
                           const QProtobufSelfcheckIterator &rhs) noexcept
    {
        Q_ASSERT(lhs.m_containerBegin == rhs.m_containerBegin);
        Q_ASSERT(lhs.m_containerEnd == rhs.m_containerEnd);
        return lhs.m_it != rhs.m_it;
    }
    friend bool operator==(const QProtobufSelfcheckIterator &lhs,
                           const QByteArray::const_iterator &other) noexcept
    {
        Q_ASSERT(lhs.m_containerBegin <= other && other <= lhs.m_containerEnd);
        return lhs.m_it == other;
    }
    friend bool operator!=(const QProtobufSelfcheckIterator &lhs,
                           const QByteArray::const_iterator &other) noexcept
    {
        Q_ASSERT(lhs.m_containerBegin <= other && other <= lhs.m_containerEnd);
        return lhs.m_it != other;
    }

    friend qint64 operator-(const QProtobufSelfcheckIterator &lhs,
                            const QProtobufSelfcheckIterator &rhs) noexcept
    {
        Q_ASSERT(lhs.m_containerBegin == rhs.m_containerBegin
                 && lhs.m_containerEnd == rhs.m_containerEnd);
        Q_ASSERT(lhs.isValid() && rhs.isValid());
        return lhs.m_it - rhs.m_it;
    }

    QByteArrayView::const_iterator m_containerBegin;
    QByteArrayView::const_iterator m_containerEnd;
    QByteArrayView::const_iterator m_it;
    bool m_hasFailed;
};

inline QProtobufSelfcheckIterator operator+(const QProtobufSelfcheckIterator &it, qsizetype length)
{
    QProtobufSelfcheckIterator copy = it;
    copy += length;
    return copy;
}

inline QProtobufSelfcheckIterator operator-(const QProtobufSelfcheckIterator &it, qsizetype length)
{
    QProtobufSelfcheckIterator copy = it;
    copy -= length;
    return copy;
}

QT_END_NAMESPACE

#endif // QPROTOBUFSELFCHECKITERATOR_P_H
