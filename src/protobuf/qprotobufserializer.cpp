// Copyright (C) 2022 The Qt Company Ltd.
// Copyright (C) 2019 Alexey Edelev <semlanik@gmail.com>, Viktor Kopp <vifactor@gmail.com>
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only
// Qt-Security score:critical reason:data-parser

#include <QtProtobuf/qprotobufserializer.h>

#include <QtProtobuf/private/protobufscalarserializers_p.h>
#include <QtProtobuf/private/qprotobufmessage_p.h>
#include <QtProtobuf/private/qprotobufregistration_p.h>
#include <QtProtobuf/private/qprotobufserializer_p.h>
#include <QtProtobuf/private/qprotobufserializerbase_p.h>
#include <QtProtobuf/private/qtprotobufdefs_p.h>
#include <QtProtobuf/private/qtprotobufserializerhelpers_p.h>
#include <QtProtobuf/qprotobufmessage.h>
#include <QtProtobuf/qtprotobuftypes.h>

#include <QtCore/qcoreapplication.h>
#include <QtCore/qlist.h>
#include <QtCore/qmetaobject.h>
#include <QtCore/qmetatype.h>
#include <QtCore/qreadwritelock.h>
#include <QtCore/qtenvironmentvariables.h>

#include <limits>

QT_BEGIN_NAMESPACE

/*!
    \class QProtobufSerializer
    \inmodule QtProtobuf
    \since 6.5
    \brief The QProtobufSerializer class is interface that represents
           basic functions for serialization/deserialization.

    The QProtobufSerializer class registers serializers/deserializers for
    classes implementing a protobuf message, inheriting \l QProtobufMessage. These
    classes are generated automatically, based on a \c{.proto} file, using the CMake
    function \l qt_add_protobuf or by running
    \l {The qtprotobufgen Tool} {qtprotobufgen} directly.

    \section1 Message size limits

    A serialized protobuf message must be smaller than 2 GiB. This is the
    biggest size that all protobuf implementations support. So
    QProtobufSerializer does not serialize a message of 2 GiB or more, and
    does not deserialize input data of 2 GiB or more. When a size limit is
    exceeded, lastError() returns
    QAbstractProtobufSerializer::Error::MessageTooLarge.

    \list
    \li Serialization limit: serialize() fails if the serialized message is
        2 GiB or larger.
    \li Deserialization limit: deserialize() fails, without parsing, if the
        input data is larger than the maximum input size. By default, it
        is the same as the serialization limit. You can make it smaller with
        setMaximumInputSize(), or with the
        \c{QT_PROTOBUF_MAXIMUM_INPUT_SIZE} environment variable. It does
        not affect serialize().
    \endlist

    The two limits are separate, like in other protobuf implementations such
    as C++ and Java. The 2 GiB serialization limit is a rule of the protobuf
    format, so it is fixed. A smaller serialization limit would not help,
    because your application creates the message itself, and serialize()
    checks the size only after the message is built in memory. The
    deserialization limit protects against input that may come from an
    untrusted source and can use a lot of memory. Only your application
    knows which size is reasonable, so you can set it.

    The environment variable is used only if you do not call
    setMaximumInputSize(). It is read once per process, the first time the
    limit is needed. If you change it later, the new value is not used.

    \note To limit memory consumption when processing untrusted data,
    set the deserialization limit according to the size of the largest
    valid message expected by your application. Keep in mind that
    deserialized messages generally occupy more memory than their
    serialized representation due to the overhead of the corresponding
    C++ objects. See \l{setMaximumInputSize()} for details.
*/

using namespace Qt::StringLiterals;
using namespace QtProtobufPrivate;
using namespace ProtobufScalarSerializers;

template<std::size_t N>
using SerializerRegistryType =
        std::array<QProtobufSerializerPrivate::ProtobufSerializationHandler, N>;

namespace {

#define QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(Type, WireType)             \
    { QMetaType::fromType<Type>(),                                              \
      QProtobufSerializerPrivate::serializeWrapper<Type, serializeBasic<Type>>, \
      deserializeBasic<Type>, ProtobufFieldPresenceChecker::isPresent<Type>, WireType }
#define QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(ListType, Type)               \
    { QMetaType::fromType<ListType>(),                                                 \
      QProtobufSerializerPrivate::serializeWrapper<ListType, serializeListType<Type>>, \
      deserializeList<Type>, ProtobufFieldPresenceChecker::isPresent<ListType>,        \
      QtProtobuf::WireTypes::LengthDelimited }

#define QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(ListType, Type, WireType) \
    { QMetaType::fromType<ListType>(),                                                        \
      QProtobufSerializerPrivate::serializeNonPackedWrapper<ListType,                         \
                                                            serializeNonPackedList<Type>>,    \
      deserializeNonPackedList<Type>, ProtobufFieldPresenceChecker::isPresent<ListType>,      \
      WireType }

constexpr SerializerRegistryType<30> IntegratedTypesSerializers = { {
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(float, QtProtobuf::WireTypes::Fixed32),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(double, QtProtobuf::WireTypes::Fixed64),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::int32,
                                                    QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::int64,
                                                    QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::uint32,
                                                    QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::uint64,
                                                    QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::sint32,
                                                    QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::sint64,
                                                    QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::fixed32,
                                                    QtProtobuf::WireTypes::Fixed32),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::fixed64,
                                                    QtProtobuf::WireTypes::Fixed64),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::sfixed32,
                                                    QtProtobuf::WireTypes::Fixed32),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::sfixed64,
                                                    QtProtobuf::WireTypes::Fixed64),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QtProtobuf::boolean,
                                                    QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QString,
                                                    QtProtobuf::WireTypes::LengthDelimited),
        QT_CONSTRUCT_PROTOBUF_SERIALIZATION_HANDLER(QByteArray,
                                                    QtProtobuf::WireTypes::LengthDelimited),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::floatList, float),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::doubleList, double),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::int32List, QtProtobuf::int32),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::int64List, QtProtobuf::int64),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::uint32List,
                                                         QtProtobuf::uint32),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::uint64List,
                                                         QtProtobuf::uint64),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::sint32List,
                                                         QtProtobuf::sint32),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::sint64List,
                                                         QtProtobuf::sint64),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::fixed32List,
                                                         QtProtobuf::fixed32),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::fixed64List,
                                                         QtProtobuf::fixed64),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::sfixed32List,
                                                         QtProtobuf::sfixed32),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::sfixed64List,
                                                         QtProtobuf::sfixed64),
        QT_CONSTRUCT_PROTOBUF_LIST_SERIALIZATION_HANDLER(QtProtobuf::boolList, QtProtobuf::boolean),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QStringList, QString, QtProtobuf::WireTypes::LengthDelimited),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QByteArrayList, QByteArray, QtProtobuf::WireTypes::LengthDelimited),
} };

constexpr SerializerRegistryType<13> IntegratedNonPackedSerializers = { {
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(QtProtobuf::floatList, float,
                                                                    QtProtobuf::WireTypes::Fixed32),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(QtProtobuf::doubleList, double,
                                                                    QtProtobuf::WireTypes::Fixed64),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::int32List, QtProtobuf::int32, QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::int64List, QtProtobuf::int64, QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::uint32List, QtProtobuf::uint32, QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::uint64List, QtProtobuf::uint64, QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::sint32List, QtProtobuf::sint32, QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::sint64List, QtProtobuf::sint64, QtProtobuf::WireTypes::Varint),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::fixed32List, QtProtobuf::fixed32, QtProtobuf::WireTypes::Fixed32),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::fixed64List, QtProtobuf::fixed64, QtProtobuf::WireTypes::Fixed64),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::sfixed32List, QtProtobuf::sfixed32, QtProtobuf::WireTypes::Fixed32),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::sfixed64List, QtProtobuf::sfixed64, QtProtobuf::WireTypes::Fixed64),
        QT_CONSTRUCT_PROTOBUF_NON_PACKED_LIST_SERIALIZATION_HANDLER(
                QtProtobuf::boolList, QtProtobuf::boolean, QtProtobuf::WireTypes::Varint),
} };

template<std::size_t N>
std::optional<QProtobufSerializerPrivate::ProtobufSerializationHandler>
findIntegratedTypeHandlerImpl(QMetaType metaType, const SerializerRegistryType<N> &registry)
{
    typename SerializerRegistryType<N>::const_iterator it = std::find_if(
            registry.begin(), registry.end(),
            [&metaType](const QProtobufSerializerPrivate::ProtobufSerializationHandler &handler) {
                return handler.metaType == metaType;
            });
    if (it == registry.end())
        return std::nullopt;
    return { *it };
}

std::optional<QProtobufSerializerPrivate::ProtobufSerializationHandler>
findIntegratedTypeHandler(QMetaType metaType, bool nonPacked)
{
    if (nonPacked)
        return findIntegratedTypeHandlerImpl(metaType, IntegratedNonPackedSerializers);

    return findIntegratedTypeHandlerImpl(metaType, IntegratedTypesSerializers);
}

constexpr char EnvMaximumInputSize[] = "QT_PROTOBUF_MAXIMUM_INPUT_SIZE";

// Any serialized protobuf message must be < 2 GiB, see
// https://protobuf.dev/programming-guides/proto-limits/.
// serialize() always uses this fixed limit.
constexpr quint32 MaxSerializeMessageSizeLimit = (2u * 1024 * 1024 * 1024) - 1;
// The default and the upper bound of the configurable limit used by
// deserialize().
constexpr quint32 MaxDeserializeMessageSizeLimit = MaxSerializeMessageSizeLimit;

// Maps a configured maximum input size to the effective limit. Values above
// the protobuf limit are clamped.
quint32 clampMaximumInputSize(quint64 configured, const char *source)
{
    if (configured > MaxDeserializeMessageSizeLimit) {
        qProtoWarning("Configured maximum input size %llu (%s) exceeds the protobuf limit of "
                      "%u bytes; clamping to the limit.",
                      static_cast<unsigned long long>(configured), source,
                      MaxDeserializeMessageSizeLimit);
        return MaxDeserializeMessageSizeLimit;
    }
    return quint32(configured);
}

// Returns nullopt if the variable is unset or invalid. An invalid value is reported
// with a warning.
std::optional<quint32> readEnvMaximumInputSize()
{
    const auto env = QtProtobufSerializerHelpers::readEnvInteger(
            EnvMaximumInputSize, 0, (std::numeric_limits<qint64>::max)());
    if (!env)
        return std::nullopt;
    return clampMaximumInputSize(quint64(*env), EnvMaximumInputSize);
}

// Reading an environment variable is not free. Serialization can run often and
// on many threads, so we do not want to read it each time. Read the variable
// only once per process, the first time a limit is needed (and no explicit
// limit is set), and cache the result. The initialization is thread-safe.
const std::optional<quint32> &envMaximumInputSize()
{
    static const std::optional<quint32> value = readEnvMaximumInputSize();
    return value;
}
} // namespace

QProtobufSerializerImpl::QProtobufSerializerImpl(QProtobufSerializerPrivate *parent) : m_parent(parent)
{

}

QProtobufSerializerImpl::~QProtobufSerializerImpl() = default;

void QProtobufSerializerImpl::reset()
{
    m_state.clear();
    m_result = {};
}

void QProtobufSerializerImpl::serializeUnknownFields(const QProtobufMessage *message)
{
    if (m_parent->preserveUnknownFields) {
        // Restore any unknown fields we have stored away:
        for (const auto &fields :
             std::as_const(QProtobufMessagePrivate::get(message)->unknownEntries)) {
            m_result += fields.join();
        }
    }
}

bool QProtobufSerializerImpl::serializeEnum(QVariant &value,
                                            const QtProtobufPrivate::QProtobufFieldInfo &fieldInfo)
{
    const auto fieldFlags = fieldInfo.fieldFlags();
    if (fieldFlags.testFlag(QtProtobufPrivate::FieldFlag::Repeated)) {
        if (!value.canConvert<QList<QtProtobuf::int64>>())
            return false;
        QList<QtProtobuf::int64> listValue = value.value<QList<QtProtobuf::int64>>();
        if (listValue.isEmpty())
            return true;

        if (fieldFlags.testFlag(QtProtobufPrivate::FieldFlag::NonPacked)) {
            const auto header = encodeHeader(fieldInfo.fieldNumber(),
                                             QtProtobuf::WireTypes::Varint);
            m_result.append(serializeNonPackedList<QtProtobuf::int64>(listValue, header));
        } else {
            m_result.append(encodeHeader(fieldInfo.fieldNumber(),
                                         QtProtobuf::WireTypes::LengthDelimited));
            m_result.append(serializeListType<QtProtobuf::int64>(listValue));
        }
    } else {
        if (!value.canConvert<QtProtobuf::int64>())
            return false;

        if (!ProtobufFieldPresenceChecker::isPresent<QtProtobuf::int64>(value)
            && !mustSerializeDefaultValue(fieldInfo.fieldFlags())) {
            return true;
        }

        m_result.append(encodeHeader(fieldInfo.fieldNumber(), QtProtobuf::WireTypes::Varint));
        m_result.append(serializeBasic<QtProtobuf::int64>(value.value<QtProtobuf::int64>()));
    }
    return true;
}

bool QProtobufSerializerImpl::serializeScalarField(const QVariant &value,
                                                   const QProtobufFieldInfo &fieldInfo)
{
    const QtProtobufPrivate::FieldFlags flags = fieldInfo.fieldFlags();
    const bool isPacked = flags.testFlag(QtProtobufPrivate::FieldFlag::NonPacked);
    auto basicHandler = findIntegratedTypeHandler(value.metaType(), isPacked);
    // Is not a protobuf scalar value type
    if (!basicHandler)
        return false;

    // Field is empty
    if (!basicHandler->isPresent(value) && !mustSerializeDefaultValue(flags))
        return true;

    const QByteArray header = encodeHeader(fieldInfo.fieldNumber(), basicHandler->wireType);
    m_result.append(basicHandler->serializer(value, header));
    return true;
}

void QProtobufSerializerImpl::serializeMessageFieldBegin()
{
    m_state.emplaceBack(std::move(m_result));
    m_result = {};
}

void QProtobufSerializerImpl::serializeMessageFieldEnd(const QProtobufMessage *message,
                                                       const QProtobufFieldInfo &fieldInfo)
{
    Q_ASSERT(!m_state.isEmpty());

    serializeUnknownFields(message);

    QByteArray last = m_state.takeLast();
    last.append(encodeHeader(fieldInfo.fieldNumber(), QtProtobuf::WireTypes::LengthDelimited));
    last.append(serializeVarintCommon<uint32_t>(m_result.size()));
    last.append(m_result);
    m_result = std::move(last);
}

QByteArray QProtobufSerializerImpl::encodeHeader(int fieldNumber, QtProtobuf::WireTypes wireType)
{
    // Encodes a property field number and its type into output bytes.

    // Header byte
    // Meaning    |  Field number |  Type
    // ---------- | ------------- | --------
    // bit number | 7  6  5  4  3 | 2  1  0

    // fieldNumber: The index of a property in parent object
    // wireType:    Serialization type used for the property with fieldNumber

    // Returns a varint-encoded fieldIndex and wireType
    [[maybe_unused]] static constexpr int32_t MaxFieldNumber =
        std::numeric_limits<uint32_t>::max() >> 3u;
    Q_ASSERT(fieldNumber >= 1 && fieldNumber <= MaxFieldNumber
             && (fieldNumber < 19000 || fieldNumber > 19999));
    uint32_t header = (uint(fieldNumber) << 3u) | uint32_t(wireType);
    return serializeVarintCommon<uint32_t>(header);
}

QProtobufDeserializerImpl::QProtobufDeserializerImpl(QProtobufSerializerPrivate *parent)
    : QProtobufDeserializerBase(true), m_parent(parent)
{
}

QProtobufDeserializerImpl::~QProtobufDeserializerImpl()
    = default;

void QProtobufDeserializerImpl::reset(QByteArrayView data)
{
    m_it = QProtobufSelfcheckIterator::fromView(data);
    m_state.clear();
    m_state.push_back(data.end());
    clearCachedValue();
    resetDepth();
}

void QProtobufDeserializerImpl::setError(QAbstractProtobufSerializer::Error error,
                                         QAnyStringView errorString)
{
    m_parent->lastError = error;
    m_parent->lastErrorString = errorString.toString();
}

bool QProtobufDeserializerImpl::hasError() const
{
    return m_parent->lastError != QAbstractProtobufSerializer::Error::None;
}

bool QProtobufDeserializerImpl::deserializeEnum(QVariant &value,
                                                const QProtobufFieldInfo &fieldInfo)
{
    const auto fieldFlags = fieldInfo.fieldFlags();
    if (fieldFlags.testFlag(QtProtobufPrivate::FieldFlag::Repeated)) {
        QMetaType metaType = value.metaType();
        value.convert(QMetaType::fromType<QList<QtProtobuf::int64>>());
        bool result = false;
        if (m_wireType == QtProtobuf::WireTypes::Varint) {
            result = deserializeNonPackedList<QtProtobuf::int64>(m_it, value);
        } else if (m_wireType == QtProtobuf::WireTypes::LengthDelimited) {
            result = deserializeList<QtProtobuf::int64>(m_it, value);
        }
        value.convert(metaType);
        return result;
    }

    return deserializeBasic<QtProtobuf::int64>(m_it, value);
}

int QProtobufDeserializerImpl::nextFieldIndex(QProtobufMessage *message)
{
    Q_ASSERT(message);

    const auto *ordering = message->propertyOrdering();
    Q_ASSERT(ordering != nullptr);

    // The end of the message that is parsed now. Every field must end before it.
    const char *messageEnd = m_state.last();
    while (m_it.isValid() && m_it.data() < messageEnd) {
        // Each iteration we expect iterator is setup to beginning of next chunk
        int fieldNumber = QtProtobuf::InvalidFieldNumber;
        const QProtobufSelfcheckIterator fieldBegin = m_it; // copy this, we may need it later
        if (!decodeHeader(m_it, fieldNumber, m_wireType)) {
            setError(QAbstractProtobufSerializer::Error::InvalidHeader,
                     "Message received doesn't contain valid header byte.");
            return -1;
        }

        int index = ordering->indexOfFieldNumber(fieldNumber);
        if (index == -1) {
            // This is an unknown field, it may have been added in a later revision
            // of the Message we are currently deserializing. We must store the
            // bytes for this field and re-emit them later if this message is
            // serialized again.
            if (auto length = skipField(fieldBegin); length < 0) {
                return -1;
            } else if (length > 0 && m_parent->preserveUnknownFields) {
                QByteArrayView fieldData(fieldBegin.data(), length);
                QProtobufMessagePrivate::storeUnknownEntry(message, fieldData, fieldNumber);
            }
            continue;
        }

        if (ordering->fieldFlags(index).testAnyFlags({ QtProtobufPrivate::FieldFlag::Message,
                                                       QtProtobufPrivate::FieldFlag::Map })) {
            auto opt = deserializeVarintCommon<QtProtobuf::uint64>(m_it);
            if (!opt) {
                reportDeserializationError();
                return -1;
            }

            quint64 length = *opt;
            // The data is cut.
            if (length > quint64(m_it.bytesLeft())) {
                setUnexpectedEndOfStreamError();
                return -1;
            }
            // The data is there, but the length does not fit in the parent message.
            const qsizetype remaining = messageEnd - m_it.data();
            if (remaining < 0 || quint64(remaining) < length) {
                setInvalidFormatError();
                return -1;
            }

            m_state.push_back(m_it.data() + length);
        }
        return index;
    }

    // A field that goes over the end of its message is an error.
    if (!m_it.isValid())
        setUnexpectedEndOfStreamError();
    else if (m_it.data() > messageEnd)
        setInvalidFormatError();

    m_state.pop_back();
    return -1;
}

bool QProtobufDeserializerImpl::deserializeScalarField(QVariant &value,
                                                       const QtProtobufPrivate::QProtobufFieldInfo
                                                           &fieldInfo)
{
    QMetaType metaType = value.metaType();

    // All repeated scalar types should have LenghtDelimited wiretype.
    // If the wiretype received from the wire is not LenghtDelimited,
    // that most probably means that we received the list in wrong
    // format. This can happen because of mismatch of the field packed
    // option in the protobuf schema on the wire ends.
    // look for non-packed list in this case. Otherwise it's the regular
    // packed repeated field.
    // See the conformance tests
    // Required.Proto3.ProtobufInput.ValidDataRepeated.*.UnpackedInput
    // for details.
    bool isNonPacked = m_wireType != QtProtobuf::WireTypes::LengthDelimited &&
        fieldInfo.fieldFlags().testFlags(FieldFlag::Repeated);

    auto basicHandler = findIntegratedTypeHandler(metaType, isNonPacked);
    if (!basicHandler)
        return false;

    // On an error below, the value is cleared and the function still returns true:
    // the field is handled as a scalar. The caller detects the failure from the
    // cleared value.
    if (basicHandler->wireType != m_wireType) {
        setError(QAbstractProtobufSerializer::Error::InvalidHeader,
                 QCoreApplication::translate("QtProtobuf",
                                             "Invalid wiretype for the %1 "
                                             "field number %1. Expected %2, received %3")
                     .arg(QString::fromUtf8(metaType.name()))
                     .arg(fieldInfo.fieldNumber())
                     .arg(basicHandler ? static_cast<int>(basicHandler->wireType) : -1)
                     .arg(static_cast<int>(m_wireType)));
        value.clear();
    } else if (!basicHandler->deserializer(m_it, value)) {
        value.clear();
        reportDeserializationError();
    }

    return true;
}

qsizetype QProtobufDeserializerImpl::skipField(const QProtobufSelfcheckIterator &fieldBegin)
{
    QAbstractProtobufSerializer::Error status = QAbstractProtobufSerializer::Error::None;
    switch (m_wireType) {
    case QtProtobuf::WireTypes::Varint:
        skipVarint(status);
        break;
    case QtProtobuf::WireTypes::Fixed32:
        skipFixed(sizeof(decltype(QtProtobuf::fixed32::t)), status);
        break;
    case QtProtobuf::WireTypes::Fixed64:
        skipFixed(sizeof(decltype(QtProtobuf::fixed64::t)), status);
        break;
    case QtProtobuf::WireTypes::LengthDelimited:
        skipLengthDelimited(status);
        break;
    case QtProtobuf::WireTypes::Unknown:
    default:
        Q_UNREACHABLE();
        return 0;
    }

    // The skip functions set the status for malformed data
    if (status != QAbstractProtobufSerializer::Error::None) {
        reportDeserializationError();
        return -1;
    }

    return std::distance(fieldBegin, m_it);
}

void QProtobufDeserializerImpl::skipVarint(QAbstractProtobufSerializer::Error &status)
{
    // On malformed input, set the status. The caller reports the error. The
    // iterator is in the failed state only if the data is cut.
    if (!deserializeVarintCommon<QtProtobuf::uint64>(m_it)) {
        status = m_it.hasFailed()
                ? QAbstractProtobufSerializer::Error::UnexpectedEndOfStream
                : QAbstractProtobufSerializer::Error::InvalidFormat;
    }
}

void QProtobufDeserializerImpl::skipFixed(qsizetype size, QAbstractProtobufSerializer::Error &status)
{
    m_it += size;
    // If the data is cut, the move fails: the iterator stays where it was and
    // is set to the failed state, so the caller reports UnexpectedEndOfStream.
    if (m_it.hasFailed())
        status = QAbstractProtobufSerializer::Error::UnexpectedEndOfStream;
}

void QProtobufDeserializerImpl::skipLengthDelimited(QAbstractProtobufSerializer::Error &status)
{
    //Get length of length-delimited field
    auto opt = deserializeVarintCommon<QtProtobuf::uint64>(m_it);
    // The length is the size of this field only, not of the whole message.
    // - *opt == bytesLeft(): this is the last field. The iterator lands on
    //   the end and the message is complete.
    // - *opt < bytesLeft(): more fields follow. This is the normal case.
    // - *opt > bytesLeft(): the field is bigger than the data. This is an
    //   error, and the iterator is not moved.
    if (!opt) {
        status = m_it.hasFailed()
            ? QAbstractProtobufSerializer::Error::UnexpectedEndOfStream
            : QAbstractProtobufSerializer::Error::InvalidFormat;
        return;
    }
    if (*opt > quint64(m_it.bytesLeft())) {
        status = QAbstractProtobufSerializer::Error::InvalidFormat;
        return;
    }

    m_it += qsizetype(*opt);
}

void QProtobufDeserializerImpl::setUnexpectedEndOfStreamError()
{
    setError(QAbstractProtobufSerializer::Error::UnexpectedEndOfStream,
             QCoreApplication::translate("QtProtobuf", "Unexpected end of stream"));
}

void QProtobufDeserializerImpl::setInvalidFormatError()
{
    setError(QAbstractProtobufSerializer::Error::InvalidFormat,
             QCoreApplication::translate("QtProtobuf",
                                         "Invalid data: malformed varint or field length"));
}

void QProtobufDeserializerImpl::reportDeserializationError()
{
    if (m_it.hasFailed())
        setUnexpectedEndOfStreamError();
    else
        setInvalidFormatError();
}

bool QProtobufDeserializerImpl::decodeHeader(QProtobufSelfcheckIterator &it, int &fieldIndex,
                                             QtProtobuf::WireTypes &wireType)
{
    if (it.bytesLeft() == 0)
        return false;
    // Read 64 bits, to not silently cut a tag that does not fit in 32 bits.
    auto opt = deserializeVarintCommon<QtProtobuf::uint64>(it);
    if (!opt || opt.value() > (std::numeric_limits<uint32_t>::max)())
        return false;
    uint32_t header = uint32_t(opt.value());
    wireType = static_cast<QtProtobuf::WireTypes>(header & 0b00000111);
    fieldIndex = header >> 3;

    constexpr int maxFieldIndex = (1 << 29) - 1;
    return fieldIndex <= maxFieldIndex && fieldIndex > 0
        && (wireType == QtProtobuf::WireTypes::Varint || wireType == QtProtobuf::WireTypes::Fixed64
            || wireType == QtProtobuf::WireTypes::Fixed32
            || wireType == QtProtobuf::WireTypes::LengthDelimited);
}

QProtobufSerializerPrivate::QProtobufSerializerPrivate() : serializer(this), deserializer(this)
{
}

quint32 QProtobufSerializerPrivate::effectiveMaximumInputSize() const
{
    if (maximumInputSize)
        return *maximumInputSize;
    return envMaximumInputSize().value_or(MaxDeserializeMessageSizeLimit);
}

void QProtobufSerializerPrivate::setMessageTooLargeError(qsizetype size, quint32 limit)
{
    lastError = QAbstractProtobufSerializer::Error::MessageTooLarge;
    lastErrorString = QCoreApplication::translate("QtProtobuf",
                                                  "Message size (%1 bytes) exceeds the maximum "
                                                  "message size (%2 bytes)")
                          .arg(size)
                          .arg(limit);
}

void QProtobufSerializerPrivate::clearError()
{
    lastError = QAbstractProtobufSerializer::Error::None;
    lastErrorString.clear();
}

/*!
    Constructs a new serializer instance.
*/
QProtobufSerializer::QProtobufSerializer() : d_ptr(new QProtobufSerializerPrivate())
{
}

/*!
    Destroys the serializer instance.
*/
QProtobufSerializer::~QProtobufSerializer() = default;

QByteArray QProtobufSerializer::serializeMessage(const QProtobufMessage *message) const
{
    d_ptr->clearError();
    d_ptr->serializer.reset();
    d_ptr->serializer.serializeMessage(message);
    d_ptr->serializer.serializeUnknownFields(message);
    auto result = d_ptr->serializer.result();
    d_ptr->serializer.reset();
    if (result.size() > qsizetype(MaxSerializeMessageSizeLimit)) {
        d_ptr->setMessageTooLargeError(result.size(), MaxSerializeMessageSizeLimit);
        return {};
    }
    return result;
}

bool QProtobufSerializer::deserializeMessage(QProtobufMessage *message, QByteArrayView data) const
{
    d_ptr->clearError();
    if (data.size() > qsizetype(d_ptr->effectiveMaximumInputSize())) {
        d_ptr->setMessageTooLargeError(data.size(), d_ptr->effectiveMaximumInputSize());
        return false;
    }
    d_ptr->deserializer.reset(data);
    d_ptr->deserializer.deserializeMessage(message);
    d_ptr->deserializer.reset({});
    return d_ptr->lastError == QAbstractProtobufSerializer::Error::None;
}

/*!
   Returns the last deserialization error for the serializer instance.
   \sa lastErrorString()
*/
QAbstractProtobufSerializer::Error QProtobufSerializer::lastError() const
{
    return d_ptr->lastError;
}

/*!
   Returns the last deserialization error string for the serializer instance.
   \sa lastError()
*/
QString QProtobufSerializer::lastErrorString() const
{
    return d_ptr->lastErrorString;
}

/*!
    Controls whether the unknown fields received from the wire should be
    stored in the resulting message or if it should be omitted, based
    on \a preserveUnknownFields.
    \since 6.7
*/
void QProtobufSerializer::shouldPreserveUnknownFields(bool preserveUnknownFields)
{
    d_ptr->preserveUnknownFields = preserveUnknownFields;
}

/*!
    \since 6.13

    Returns the maximum size, in bytes, that deserialize() will accept.

    If the input data is larger than this value, deserialize() returns
    \c false without parsing, and lastError() returns
    QAbstractProtobufSerializer::Error::MessageTooLarge.
    This value does not affect serialize().

    The value is chosen in this order:
    \list 1
    \li The size set with setMaximumInputSize().
    \li The \c{QT_PROTOBUF_MAXIMUM_INPUT_SIZE} environment variable, if it
        is set to a non-negative integer. It is read once per process, the
        first time the limit is needed. Later changes to it are not used.
    \li The default: \c{2 GiB - 1}.
    \endlist

    A value of \c{0} allows only empty input data. Values larger than
    \c{2 GiB - 1} are reduced to that value.

    \sa setMaximumInputSize()
*/
quint64 QProtobufSerializer::maximumInputSize() const
{
    return d_ptr->effectiveMaximumInputSize();
}

/*!
    \since 6.13

    Sets the maximum size, in bytes, that deserialize() will accept to \a size.
    This size is used instead of the \c{QT_PROTOBUF_MAXIMUM_INPUT_SIZE}
    environment variable. It does not affect serialize().

    A \a size of \c{0} allows only empty input data. Values larger than
    \c{2 GiB - 1} are reduced to that value.

    When deserializing data from untrusted sources, it is recommended to
    set this limit close to the size of the largest valid message your
    application is expected to receive. Keep in mind that deserialized
    messages generally occupy more memory than their serialized
    representation due to the overhead of the C++ objects that hold
    the data.

    \sa maximumInputSize()
*/
void QProtobufSerializer::setMaximumInputSize(quint64 size)
{
    d_ptr->maximumInputSize = clampMaximumInputSize(size, "setMaximumInputSize()");
}

/*!
    \since 6.13

    \include qprotobuf-depth-limit.qdocinc depth-limit-getter

    \note Each map field entry whose value is a message counts as two levels:
    the entry and its value.

    \sa setDeserializationDepthLimit()
*/
int QProtobufSerializer::deserializationDepthLimit() const
{
    return d_ptr->deserializer.deserializationDepthLimit();
}

/*!
    \since 6.13

    \include qprotobuf-depth-limit.qdocinc depth-limit-setter

    \sa deserializationDepthLimit()
*/
void QProtobufSerializer::setDeserializationDepthLimit(int limit)
{
    if (!QtProtobufSerializerHelpers::checkRecursionLimit(limit,
                                                          "setDeserializationDepthLimit()")) {
        return;
    }
    d_ptr->deserializer.setDeserializationDepthLimit(limit);
}

QT_END_NAMESPACE
