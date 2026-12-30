// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>
#include <satip/tunerequest.h>

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include <functional>
#include <optional>
#include <variant>

// MPEG-2 PSI (ISO/IEC 13818-1), DVB SI (ETSI EN 300 468) and the AIT (ETSI TS 102 809).
namespace satip::si {

namespace Pid {
constexpr quint16 Pat = 0x0000;
constexpr quint16 Nit = 0x0010;
constexpr quint16 Sdt = 0x0011; // and BAT
constexpr quint16 Eit = 0x0012;
constexpr quint16 Tdt = 0x0014; // and TOT
}

namespace TableId {
constexpr quint8 Pat = 0x00;
constexpr quint8 Pmt = 0x02;
constexpr quint8 NitActual = 0x40;
constexpr quint8 NitOther = 0x41;
constexpr quint8 SdtActual = 0x42;
constexpr quint8 SdtOther = 0x46;
constexpr quint8 Bat = 0x4A;
constexpr quint8 EitPfActual = 0x4E;
constexpr quint8 EitPfOther = 0x4F;
constexpr quint8 EitScheduleFirst = 0x50; // 0x50-0x5F actual, 0x60-0x6F other
constexpr quint8 EitScheduleLast = 0x6F;
constexpr quint8 Tdt = 0x70;
constexpr quint8 Tot = 0x73;
constexpr quint8 Ait = 0x74;
}

// CRC-32 of MPEG-2 (polynomial 0x04C11DB7, no reflection). Over a whole
// section including its CRC it is 0.
SATIP_EXPORT quint32 crc32(const char *data, qsizetype size);

// ---- Text and time ----

// A DVB string (EN 300 468 Annex A): an optional character table byte, then
// the text. Emphasis codes are dropped, the CR/LF code becomes '\n'.
SATIP_EXPORT QString decodeText(const char *data, qsizetype size);
inline QString decodeText(const QByteArray &bytes) { return decodeText(bytes.constData(), bytes.size()); }

// 40-bit MJD + BCD UTC time. Invalid for all ones (undefined).
SATIP_EXPORT QDateTime decodeMjdTime(const uchar *p);
// 24-bit BCD hhmmss as seconds; -1 when not BCD.
SATIP_EXPORT int decodeBcdDuration(const uchar *p);

// ---- Sections ----

struct SATIP_EXPORT Section
{
    quint16 pid = 0;
    QByteArray data; // the whole section, header and CRC included

    quint8 tableId() const { return quint8(data.at(0)); }
    bool longForm() const { return data.size() >= 3 && (uchar(data.at(1)) & 0x80); }
    quint16 tableIdExtension() const;
    quint8 version() const;
    bool currentNext() const;
    quint8 sectionNumber() const;
    quint8 lastSectionNumber() const;
    // Long form: between the 8-byte header and the CRC. Short form: after the 3-byte header.
    const uchar *payload() const;
    int payloadSize() const;
};

// Collects sections from TS packets for the PIDs asked for.
class SATIP_EXPORT SectionDemux
{
public:
    using Callback = std::function<void(const Section &)>;

    explicit SectionDemux(Callback callback) : m_callback(std::move(callback)) {}

    void addPid(quint16 pid);
    void removePid(quint16 pid);
    bool hasPid(quint16 pid) const { return m_pids.contains(pid); }
    void reset();

    // Any number of bytes; packets may be split across calls.
    void feed(const char *data, qsizetype size);
    void feedPacket(const uchar *packet);

    quint64 crcErrors() const { return m_crcErrors; }
    quint64 continuityErrors() const { return m_ccErrors; }

private:
    struct PidState
    {
        QByteArray buffer;
        int lastCc = -1;
        bool collecting = false;
    };

    void collect(quint16 pid, PidState &state, const uchar *data, int size);
    void emitComplete(quint16 pid, PidState &state);

    Callback m_callback;
    QHash<quint16, PidState> m_pids;
    QByteArray m_partial; // the start of a packet not complete yet
    quint64 m_crcErrors = 0;
    quint64 m_ccErrors = 0;
};

// ---- Descriptors ----

struct SATIP_EXPORT Descriptor
{
    quint8 tag = 0;
    QByteArray data;
};
using DescriptorList = QList<Descriptor>;

SATIP_EXPORT DescriptorList parseDescriptors(const uchar *p, int size);
SATIP_EXPORT const Descriptor *findDescriptor(const DescriptorList &list, quint8 tag);

struct SATIP_EXPORT SatelliteDelivery
{
    quint32 frequencyKhz = 0;
    int orbitalPosition = 0; // tenths of a degree, east positive
    Polarization polarization = Polarization::Horizontal;
    std::optional<RollOff> rollOff; // DVB-S2 only
    DeliverySystem system = DeliverySystem::DvbS;
    std::optional<Modulation> modulation;
    quint32 symbolRate = 0; // symbols/s
    std::optional<Fec> fec;
};

struct SATIP_EXPORT CableDelivery
{
    quint32 frequencyKhz = 0;
    std::optional<Modulation> modulation;
    quint32 symbolRate = 0;
    std::optional<Fec> fec;
};

struct SATIP_EXPORT TerrestrialDelivery
{
    quint32 frequencyHz = 0;
    double bandwidthMhz = 8;
    std::optional<Modulation> modulation;
    std::optional<GuardInterval> guardInterval;
    std::optional<TransmissionMode> transmissionMode;
    std::optional<Fec> codeRate; // high priority stream
    bool otherFrequencies = false;
};

struct SATIP_EXPORT T2Delivery
{
    int plpId = 0;
    int t2SystemId = 0;
    bool miso = false;
    std::optional<double> bandwidthMhz;
    std::optional<GuardInterval> guardInterval;
    std::optional<TransmissionMode> transmissionMode;
    QList<quint32> centreFrequenciesHz;
};

using Delivery = std::variant<std::monostate, SatelliteDelivery, CableDelivery, TerrestrialDelivery, T2Delivery>;

SATIP_EXPORT std::optional<SatelliteDelivery> parseSatelliteDelivery(const Descriptor &d);
SATIP_EXPORT std::optional<CableDelivery> parseCableDelivery(const Descriptor &d);
SATIP_EXPORT std::optional<TerrestrialDelivery> parseTerrestrialDelivery(const Descriptor &d);
SATIP_EXPORT std::optional<T2Delivery> parseT2Delivery(const Descriptor &d);

// The SAT>IP query for a transport stream. src is for satellite only.
SATIP_EXPORT TuneRequest toTuneRequest(const SatelliteDelivery &d, int src = 1);
SATIP_EXPORT TuneRequest toTuneRequest(const CableDelivery &d);
SATIP_EXPORT TuneRequest toTuneRequest(const TerrestrialDelivery &d);
// The T2 descriptor often has no frequency; give the one tuned to.
SATIP_EXPORT TuneRequest toTuneRequest(const T2Delivery &d, double frequencyMhz);

// ---- Tables ----

struct SATIP_EXPORT Pat
{
    quint16 transportStreamId = 0;
    quint8 version = 0;
    struct Program
    {
        quint16 programNumber = 0;
        quint16 pmtPid = 0;
    };
    QList<Program> programs; // program 0 (the NIT PID) left out
    std::optional<quint16> nitPid;
};

struct SATIP_EXPORT ElementaryStream
{
    enum class Kind { Video, Audio, Subtitles, Teletext, Data, Other };

    quint8 streamType = 0;
    quint16 pid = 0;
    DescriptorList descriptors;

    Kind kind = Kind::Other;
    QString codec;     // "MPEG-2", "H.264", "HEVC", "MPEG audio", "AC-3", "E-AC-3", "AAC", "DVB subtitles", ...
    QString language;  // ISO 639-2 code of the first language, lower case
    quint8 audioType = 0; // from the ISO 639 descriptor: 3 is audio description

    bool isAit() const;
};

struct SATIP_EXPORT Pmt
{
    quint16 programNumber = 0;
    quint8 version = 0;
    quint16 pcrPid = 0x1fff;
    DescriptorList descriptors;
    QList<ElementaryStream> streams;
    bool scrambled = false; // a CA descriptor at program or stream level
};

struct SATIP_EXPORT Service
{
    quint16 serviceId = 0;
    bool eitSchedule = false;
    bool eitPresentFollowing = false;
    quint8 runningStatus = 0;
    bool freeCaMode = false; // true: at least one stream scrambled
    quint8 serviceType = 0;  // 0x01 TV SD, 0x02 radio, 0x16/0x19/0x1F TV HD and more
    QString providerName;
    QString name;

    bool isTv() const;
    bool isRadio() const;
    bool isHd() const;
};

struct SATIP_EXPORT Sdt
{
    bool actual = true;
    quint16 transportStreamId = 0;
    quint16 originalNetworkId = 0;
    quint8 version = 0;
    QList<Service> services;
};

struct SATIP_EXPORT TransportStream
{
    quint16 transportStreamId = 0;
    quint16 originalNetworkId = 0;
    Delivery delivery;
    struct ServiceRef
    {
        quint16 serviceId = 0;
        quint8 serviceType = 0;
    };
    QList<ServiceRef> services;     // service_list_descriptor
    struct Lcn
    {
        quint16 serviceId = 0;
        quint16 number = 0;
        bool visible = true;
    };
    QList<Lcn> logicalChannels;     // logical_channel_descriptor (0x83)
    DescriptorList descriptors;
};

struct SATIP_EXPORT Nit
{
    bool actual = true;
    quint16 networkId = 0;
    quint8 version = 0;
    QString networkName;
    DescriptorList descriptors;
    QList<TransportStream> transportStreams;
};

struct SATIP_EXPORT Event
{
    quint16 eventId = 0;
    QDateTime start; // UTC; invalid when undefined
    int durationSeconds = 0;
    quint8 runningStatus = 0; // 4: running
    bool freeCaMode = false;
    QString language;
    QString name;
    QString shortText;
    QString extendedText;
    QList<quint8> contentNibbles; // content_nibble_level_1 << 4 | level_2
    int minimumAge = 0;           // from parental_rating, 0 when none
};

struct SATIP_EXPORT Eit
{
    quint8 tableId = 0;
    quint16 serviceId = 0;
    quint16 transportStreamId = 0;
    quint16 originalNetworkId = 0;
    quint8 version = 0;
    quint8 sectionNumber = 0;
    QList<Event> events;

    bool actual() const { return tableId == TableId::EitPfActual || (tableId >= 0x50 && tableId <= 0x5F); }
    bool presentFollowing() const { return tableId == TableId::EitPfActual || tableId == TableId::EitPfOther; }
};

struct SATIP_EXPORT TimeOffset
{
    QString country;  // ISO 3166 alpha-3
    int region = 0;
    int offsetMinutes = 0; // signed
    QDateTime nextChange;
    int nextOffsetMinutes = 0;
};

struct SATIP_EXPORT TimeInfo
{
    QDateTime utc;
    bool fromTot = false;
    QList<TimeOffset> offsets;
};

// An HbbTV application. The one with autostart opens with the channel, and is
// what the red button shows.
struct SATIP_EXPORT Application
{
    enum Control : quint8 { AutoStart = 1, Present = 2, Destroy = 3, Kill = 4, Disabled = 7 };

    quint32 organisationId = 0;
    quint16 applicationId = 0;
    quint8 control = 0;
    quint8 priority = 0;
    QString name;
    QString url; // empty when it only comes with the broadcast
};

struct SATIP_EXPORT Ait
{
    static constexpr quint16 HbbTv = 0x0010;

    quint16 pid = 0;
    quint16 applicationType = 0;
    bool test = false;
    quint8 version = 0;
    QList<Application> applications;
};

// Parsers for one section each; nullopt when it is broken.
SATIP_EXPORT std::optional<Pat> parsePat(const Section &s);
SATIP_EXPORT std::optional<Pmt> parsePmt(const Section &s);
SATIP_EXPORT std::optional<Sdt> parseSdt(const Section &s);
SATIP_EXPORT std::optional<Nit> parseNit(const Section &s);
SATIP_EXPORT std::optional<Eit> parseEit(const Section &s);
SATIP_EXPORT std::optional<TimeInfo> parseTime(const Section &s);
SATIP_EXPORT std::optional<Ait> parseAit(const Section &s);

// Reads TS and reports tables: PAT, the PMTs it names, their AITs, NIT, SDT and
// TDT/TOT once complete and whenever their version changes, and every new EIT
// section. Tables split over several sections are merged into one.
class SATIP_EXPORT Decoder
{
public:
    struct Callbacks
    {
        std::function<void(const Pat &)> pat;
        std::function<void(const Pmt &)> pmt;
        std::function<void(const Nit &)> nit;
        std::function<void(const Sdt &)> sdt;
        std::function<void(const Eit &)> eit;
        std::function<void(const TimeInfo &)> time;
        std::function<void(const Ait &)> ait;
    };

    struct Options
    {
        bool pmt = true;
        bool nit = true;
        bool nitOther = false;
        bool sdtOther = false;
        bool eit = true;
        bool eitOther = false;
        bool eitSchedule = false;
        bool time = true;
        bool ait = false;
    };

    explicit Decoder(Callbacks callbacks);
    Decoder(Callbacks callbacks, const Options &options);
    ~Decoder();
    Decoder(const Decoder &) = delete;
    Decoder &operator=(const Decoder &) = delete;

    void feed(const char *data, qsizetype size);
    void feed(const QByteArray &data) { feed(data.constData(), data.size()); }
    void reset();

    const SectionDemux &demux() const;
    // The PIDs worth asking a server for: 0, 16, 17, 18, 20, the PMTs and AITs.
    QList<quint16> pids() const;

private:
    struct Private;
    Private *d;
};

}
