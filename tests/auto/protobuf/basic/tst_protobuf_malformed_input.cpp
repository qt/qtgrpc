// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include "basicmessages.qpb.h"

#include <QtProtobuf/qprotobufserializer.h>

#include <QtCore/qbytearray.h>

#include <QtTest/qtest.h>

#include <limits>

using namespace qtprotobufnamespace::tests;
using Error = QAbstractProtobufSerializer::Error;

class tst_protobuf_malformed_input : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void validMaxVarint();
    void validNegativeInt32();
    void validPaddedVarint();
    void varintTooLong();
    void varintExtraBitsInLastByte();
    void varintTruncated();
    void messageLengthOverflow();
    void tagTooWide();
    void tagTooWideUnknownField();
    void skipValidUnknownFields();
    void skipUnknownFieldEndsAtDataEnd();
    void skipUnknownVarintTruncated();
    void skipUnknownVarintTooLong();
    void skipUnknownLengthTooBig();
    void skipUnknownLengthHuge();
    void skipUnknownLengthTruncated();
    void skipUnknownLengthMalformed();
    void skipUnknownFixed();
};

static QByteArray hex(const char *str)
{
    return QByteArray::fromHex(str);
}

void tst_protobuf_malformed_input::validMaxVarint()
{
    // The longest valid varint has 10 bytes. The last byte is 1.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(msg.deserialize(&serializer, hex("08ffffffffffffffffff01")));
    QCOMPARE(serializer.lastError(), Error::None);
    QCOMPARE(msg.testFieldInt(), std::numeric_limits<quint64>::max());
}

void tst_protobuf_malformed_input::validNegativeInt32()
{
    // A negative int32 is sent as a 10 bytes varint. It must stay valid.
    QProtobufSerializer serializer;
    SimpleIntMessage msg;
    QVERIFY(msg.deserialize(&serializer, hex("08ffffffffffffffffff01")));
    QCOMPARE(serializer.lastError(), Error::None);
    QCOMPARE(msg.testFieldInt(), -1);
}

void tst_protobuf_malformed_input::validPaddedVarint()
{
    // The value 1 written with 10 bytes. The 10th byte is 0, so it only pads
    // the number. This is not minimal, but it is valid.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(msg.deserialize(&serializer, hex("0881808080808080808000")));
    QCOMPARE(serializer.lastError(), Error::None);
    QCOMPARE(msg.testFieldInt(), 1u);
}

void tst_protobuf_malformed_input::varintTooLong()
{
    // 11 bytes: the 10th byte has a continuation bit.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("08ffffffffffffffffff8001")));
    QCOMPARE(serializer.lastError(), Error::InvalidFormat);
}

void tst_protobuf_malformed_input::varintExtraBitsInLastByte()
{
    // Only bit 0 of the 10th byte is a value bit. Like C++, Java and upb, the
    // other bits are dropped: the 10th byte 2 gives bit 63 = 0.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(msg.deserialize(&serializer, hex("08ffffffffffffffffff02")));
    QCOMPARE(serializer.lastError(), Error::None);
    QCOMPARE(msg.testFieldInt(), Q_UINT64_C(0x7fffffffffffffff));
}

void tst_protobuf_malformed_input::varintTruncated()
{
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("08ffff")));
    QCOMPARE(serializer.lastError(), Error::UnexpectedEndOfStream);
}

void tst_protobuf_malformed_input::messageLengthOverflow()
{
    // Field 2 of ComplexMessage is a nested message. Its length varint is
    // malformed: the 10th byte has a continuation bit.
    QProtobufSerializer serializer;
    ComplexMessage msg;
    QVERIFY(!msg.deserialize(&serializer, hex("12" "ffffffffffffffffff8001")));
    QCOMPARE(serializer.lastError(), Error::InvalidFormat);

    // The length varint is cut by the end of the data.
    QVERIFY(!msg.deserialize(&serializer, hex("12ff")));
    QCOMPARE(serializer.lastError(), Error::UnexpectedEndOfStream);
}

void tst_protobuf_malformed_input::tagTooWide()
{
    // The tag is 0x100000008. Cut to 32 bits it would be field 1, varint.
    // It must be rejected.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("888080801001")));
    QCOMPARE(serializer.lastError(), Error::InvalidHeader);
}

void tst_protobuf_malformed_input::tagTooWideUnknownField()
{
    // Same as above, but the cut tag is field 15, which the message does not
    // have.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("f88080801001")));
    QCOMPARE(serializer.lastError(), Error::InvalidHeader);
}

// Field 15 is not in SimpleUInt64Message, so the parser must skip it. Its tag
// is 0x78 for varint and 0x7a for length-delimited.
void tst_protobuf_malformed_input::skipValidUnknownFields()
{
    QProtobufSerializer serializer;
    serializer.shouldPreserveUnknownFields(false);
    SimpleUInt64Message msg;
    // varint 300, string "ab", 10 bytes varint, then known field 1 = 5.
    QVERIFY(msg.deserialize(&serializer,
                            hex("78ac02" "7a026162" "78ffffffffffffffffff01" "0805")));
    QCOMPARE(serializer.lastError(), Error::None);
    QCOMPARE(msg.testFieldInt(), 5u);
}

void tst_protobuf_malformed_input::skipUnknownFieldEndsAtDataEnd()
{
    // The skipped field ends exactly at the end of the data. The iterator
    // lands on the end, which is valid, so this is not an error.
    QProtobufSerializer serializer;
    serializer.shouldPreserveUnknownFields(false);
    SimpleUInt64Message msg;

    // Known field 1 = 5, then an unknown length-delimited field "ab".
    QVERIFY(msg.deserialize(&serializer, hex("0805" "7a026162")));
    QCOMPARE(serializer.lastError(), Error::None);
    QCOMPARE(msg.testFieldInt(), 5u);

    // The same with an unknown varint at the end.
    SimpleUInt64Message msg2;
    QVERIFY(msg2.deserialize(&serializer, hex("0805" "7801")));
    QCOMPARE(serializer.lastError(), Error::None);
    QCOMPARE(msg2.testFieldInt(), 5u);
}

void tst_protobuf_malformed_input::skipUnknownVarintTruncated()
{
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("78ff")));
    QCOMPARE(serializer.lastError(), Error::UnexpectedEndOfStream);
}

void tst_protobuf_malformed_input::skipUnknownVarintTooLong()
{
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("78ffffffffffffffffff8001")));
    QCOMPARE(serializer.lastError(), Error::InvalidFormat);
}

void tst_protobuf_malformed_input::skipUnknownLengthTooBig()
{
    // The length is 5, but only 2 bytes follow.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("7a050102")));
    QCOMPARE(serializer.lastError(), Error::InvalidFormat);
}

void tst_protobuf_malformed_input::skipUnknownLengthHuge()
{
    // The length is 2^64 - 1. As a signed number it is -1, which must not move
    // the iterator back.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("0805" "7a" "ffffffffffffffffff01" "0801")));
    QCOMPARE(serializer.lastError(), Error::InvalidFormat);

    // The length is 2^63, which is negative as a signed number too.
    QVERIFY(!msg.deserialize(&serializer, hex("7a" "80808080808080808001" "00")));
    QCOMPARE(serializer.lastError(), Error::InvalidFormat);
}

void tst_protobuf_malformed_input::skipUnknownLengthTruncated()
{
    // The length varint is cut by the end of the data.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("7a80")));
    QCOMPARE(serializer.lastError(), Error::UnexpectedEndOfStream);
}

void tst_protobuf_malformed_input::skipUnknownLengthMalformed()
{
    // The length varint is malformed: the 10th byte has a continuation bit, so
    // the varint has more than 10 bytes. This is not a cut, so it is
    // InvalidFormat.
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;
    QVERIFY(!msg.deserialize(&serializer, hex("7a" "ffffffffffffffffff8001")));
    QCOMPARE(serializer.lastError(), Error::InvalidFormat);
}

void tst_protobuf_malformed_input::skipUnknownFixed()
{
    QProtobufSerializer serializer;
    SimpleUInt64Message msg;

    // Unknown fixed32 (tag 0x7d) with 3 of 4 bytes.
    QVERIFY(!msg.deserialize(&serializer, hex("7d010203")));
    QCOMPARE(serializer.lastError(), Error::UnexpectedEndOfStream);

    // Unknown fixed64 (tag 0x79) with 7 of 8 bytes.
    QVERIFY(!msg.deserialize(&serializer, hex("7901020304050607")));
    QCOMPARE(serializer.lastError(), Error::UnexpectedEndOfStream);

    // No bytes at all after the tag.
    QVERIFY(!msg.deserialize(&serializer, hex("7d")));
    QCOMPARE(serializer.lastError(), Error::UnexpectedEndOfStream);

    // Complete fixed fields at the end of the data are valid.
    serializer.shouldPreserveUnknownFields(false);
    QVERIFY(msg.deserialize(&serializer, hex("0805" "7d01020304" "790102030405060708")));
    QCOMPARE(serializer.lastError(), Error::None);
    QCOMPARE(msg.testFieldInt(), 5u);
}

QTEST_MAIN(tst_protobuf_malformed_input)
#include "tst_protobuf_malformed_input.moc"
