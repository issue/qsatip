// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/si.h>

namespace satip::si {

namespace {

namespace Tag {
constexpr quint8 Ca = 0x09;
constexpr quint8 Iso639 = 0x0A;
constexpr quint8 NetworkName = 0x40;
constexpr quint8 ServiceList = 0x41;
constexpr quint8 SatelliteDelivery = 0x43;
constexpr quint8 CableDelivery = 0x44;
constexpr quint8 Service = 0x48;
constexpr quint8 ShortEvent = 0x4D;
constexpr quint8 ExtendedEvent = 0x4E;
constexpr quint8 Content = 0x54;
constexpr quint8 ParentalRating = 0x55;
constexpr quint8 Teletext = 0x56;
constexpr quint8 LocalTimeOffset = 0x58;
constexpr quint8 Subtitling = 0x59;
constexpr quint8 TerrestrialDelivery = 0x5A;
constexpr quint8 Ac3 = 0x6A;
constexpr quint8 ApplicationSignalling = 0x6F;
constexpr quint8 Eac3 = 0x7A;
constexpr quint8 Dts = 0x7B;
constexpr quint8 Aac = 0x7C;
constexpr quint8 Extension = 0x7F;
constexpr quint8 LogicalChannel = 0x83;
}

// Tags of their own inside an AIT
namespace AitTag {
constexpr quint8 Application = 0x00;
constexpr quint8 ApplicationName = 0x01;
constexpr quint8 TransportProtocol = 0x02;
constexpr quint8 SimpleLocation = 0x15;
}

constexpr quint16 ProtocolHttp = 0x0003;

constexpr quint8 ExtT2Delivery = 0x04;
constexpr quint8 ExtAc4 = 0x15;

quint16 u16(const uchar *p)
{
    return quint16(p[0] << 8 | p[1]);
}

quint32 u32(const uchar *p)
{
    return quint32(p[0]) << 24 | quint32(p[1]) << 16 | quint32(p[2]) << 8 | p[3];
}

// Reads n BCD digits starting at the high nibble of p[0].
quint32 bcdDigits(const uchar *p, int n)
{
    quint32 v = 0;
    for (int i = 0; i < n; ++i) {
        const int nibble = (i % 2 == 0) ? p[i / 2] >> 4 : p[i / 2] & 0x0f;
        v = v * 10 + quint32(qMin(nibble, 9));
    }
    return v;
}

const uchar *bytes(const Descriptor &d)
{
    return reinterpret_cast<const uchar *>(d.data.constData());
}

QString language(const uchar *p)
{
    return QString::fromLatin1(reinterpret_cast<const char *>(p), 3).toLower();
}

std::optional<Fec> innerFec(int v)
{
    switch (v) {
    case 1: return Fec::F12;
    case 2: return Fec::F23;
    case 3: return Fec::F34;
    case 4: return Fec::F56;
    case 5: return Fec::F78;
    case 6: return Fec::F89;
    case 7: return Fec::F35;
    case 8: return Fec::F45;
    case 9: return Fec::F910;
    default: return std::nullopt;
    }
}

// Descriptors of a loop whose 12-bit length is at p; moves p past them.
bool readDescriptorLoop(const uchar *&p, const uchar *end, DescriptorList &out)
{
    if (end - p < 2)
        return false;
    const int length = (p[0] & 0x0f) << 8 | p[1];
    p += 2;
    if (end - p < length)
        return false;
    out = parseDescriptors(p, length);
    p += length;
    return true;
}

ElementaryStream describeStream(quint8 type, quint16 pid, DescriptorList descriptors)
{
    using Kind = ElementaryStream::Kind;
    ElementaryStream es;
    es.streamType = type;
    es.pid = pid;
    es.descriptors = std::move(descriptors);

    auto set = [&es](Kind kind, const char *codec) {
        es.kind = kind;
        es.codec = QString::fromLatin1(codec);
    };
    switch (type) {
    case 0x01: set(Kind::Video, "MPEG-1"); break;
    case 0x02: set(Kind::Video, "MPEG-2"); break;
    case 0x10: set(Kind::Video, "MPEG-4"); break;
    case 0x1B: set(Kind::Video, "H.264"); break;
    case 0x24: set(Kind::Video, "HEVC"); break;
    case 0x33: set(Kind::Video, "VVC"); break;
    case 0x03:
    case 0x04: set(Kind::Audio, "MPEG audio"); break;
    case 0x0F: set(Kind::Audio, "AAC"); break;
    case 0x11: set(Kind::Audio, "AAC LATM"); break;
    case 0x81: set(Kind::Audio, "AC-3"); break;
    case 0x87: set(Kind::Audio, "E-AC-3"); break;
    case 0x05:
    case 0x0A:
    case 0x0B:
    case 0x0C:
    case 0x0D: set(Kind::Data, "Data"); break;
    default: break;
    }

    for (const Descriptor &d : es.descriptors) {
        const uchar *p = bytes(d);
        const int n = int(d.data.size());
        switch (d.tag) {
        case Tag::Iso639:
            if (n >= 4) {
                if (es.language.isEmpty())
                    es.language = language(p);
                es.audioType = p[3];
            }
            break;
        case Tag::Ac3:
            if (type == 0x06)
                set(Kind::Audio, "AC-3");
            break;
        case Tag::Eac3:
            if (type == 0x06)
                set(Kind::Audio, "E-AC-3");
            break;
        case Tag::Dts:
            if (type == 0x06)
                set(Kind::Audio, "DTS");
            break;
        case Tag::ApplicationSignalling:
            if (type == 0x05)
                set(Kind::Data, "AIT");
            break;
        case Tag::Aac:
            if (type == 0x06)
                set(Kind::Audio, "AAC");
            break;
        case Tag::Extension:
            if (type == 0x06 && n >= 1 && p[0] == ExtAc4)
                set(Kind::Audio, "AC-4");
            break;
        case Tag::Subtitling:
            set(Kind::Subtitles, "DVB subtitles");
            if (n >= 3 && es.language.isEmpty())
                es.language = language(p);
            break;
        case Tag::Teletext:
            set(Kind::Teletext, "Teletext");
            if (n >= 3 && es.language.isEmpty())
                es.language = language(p);
            break;
        default:
            break;
        }
    }
    return es;
}

}

DescriptorList parseDescriptors(const uchar *p, int size)
{
    DescriptorList list;
    int pos = 0;
    while (pos + 2 <= size) {
        const int length = p[pos + 1];
        if (pos + 2 + length > size)
            break;
        list.append({p[pos], QByteArray(reinterpret_cast<const char *>(p + pos + 2), length)});
        pos += 2 + length;
    }
    return list;
}

const Descriptor *findDescriptor(const DescriptorList &list, quint8 tag)
{
    for (const Descriptor &d : list) {
        if (d.tag == tag)
            return &d;
    }
    return nullptr;
}

// ---- Delivery system descriptors ----

std::optional<SatelliteDelivery> parseSatelliteDelivery(const Descriptor &d)
{
    if (d.tag != Tag::SatelliteDelivery || d.data.size() < 11)
        return std::nullopt;
    const uchar *p = bytes(d);
    SatelliteDelivery s;
    s.frequencyKhz = bcdDigits(p, 8) * 10;
    const int position = int(bcdDigits(p + 4, 4));
    const bool east = p[6] & 0x80;
    s.orbitalPosition = east ? position : -position;
    s.polarization = Polarization((p[6] >> 5) & 3);
    const bool s2 = p[6] & 0x04;
    s.system = s2 ? DeliverySystem::DvbS2 : DeliverySystem::DvbS;
    if (s2) {
        switch ((p[6] >> 3) & 3) {
        case 0: s.rollOff = RollOff::R035; break;
        case 1: s.rollOff = RollOff::R025; break;
        case 2: s.rollOff = RollOff::R020; break;
        default: break;
        }
    }
    switch (p[6] & 3) {
    case 1: s.modulation = Modulation::Qpsk; break;
    case 2: s.modulation = Modulation::Psk8; break;
    default: break; // auto, or 16QAM which SAT>IP has no value for
    }
    s.symbolRate = bcdDigits(p + 7, 7) * 100;
    s.fec = innerFec(p[10] & 0x0f);
    return s;
}

std::optional<CableDelivery> parseCableDelivery(const Descriptor &d)
{
    if (d.tag != Tag::CableDelivery || d.data.size() < 11)
        return std::nullopt;
    const uchar *p = bytes(d);
    CableDelivery c;
    c.frequencyKhz = bcdDigits(p, 8) / 10;
    switch (p[6]) {
    case 1: c.modulation = Modulation::Qam16; break;
    case 2: c.modulation = Modulation::Qam32; break;
    case 3: c.modulation = Modulation::Qam64; break;
    case 4: c.modulation = Modulation::Qam128; break;
    case 5: c.modulation = Modulation::Qam256; break;
    default: break;
    }
    c.symbolRate = bcdDigits(p + 7, 7) * 100;
    c.fec = innerFec(p[10] & 0x0f);
    return c;
}

std::optional<TerrestrialDelivery> parseTerrestrialDelivery(const Descriptor &d)
{
    if (d.tag != Tag::TerrestrialDelivery || d.data.size() < 7)
        return std::nullopt;
    const uchar *p = bytes(d);
    TerrestrialDelivery t;
    t.frequencyHz = u32(p) * 10;
    static constexpr double bandwidths[] = {8, 7, 6, 5};
    const int bw = p[4] >> 5;
    if (bw < 4)
        t.bandwidthMhz = bandwidths[bw];
    switch (p[5] >> 6) {
    case 0: t.modulation = Modulation::Qpsk; break;
    case 1: t.modulation = Modulation::Qam16; break;
    case 2: t.modulation = Modulation::Qam64; break;
    default: break;
    }
    switch (p[5] & 7) {
    case 0: t.codeRate = Fec::F12; break;
    case 1: t.codeRate = Fec::F23; break;
    case 2: t.codeRate = Fec::F34; break;
    case 3: t.codeRate = Fec::F56; break;
    case 4: t.codeRate = Fec::F78; break;
    default: break;
    }
    static constexpr GuardInterval guards[] = {GuardInterval::G1_32, GuardInterval::G1_16, GuardInterval::G1_8,
                                               GuardInterval::G1_4};
    t.guardInterval = guards[(p[6] >> 3) & 3];
    switch ((p[6] >> 1) & 3) {
    case 0: t.transmissionMode = TransmissionMode::T2k; break;
    case 1: t.transmissionMode = TransmissionMode::T8k; break;
    case 2: t.transmissionMode = TransmissionMode::T4k; break;
    default: break;
    }
    t.otherFrequencies = p[6] & 1;
    return t;
}

std::optional<T2Delivery> parseT2Delivery(const Descriptor &d)
{
    if (d.tag != Tag::Extension || d.data.size() < 4 || uchar(d.data.at(0)) != ExtT2Delivery)
        return std::nullopt;
    const uchar *p = bytes(d);
    const int n = int(d.data.size());
    T2Delivery t;
    t.plpId = p[1];
    t.t2SystemId = u16(p + 2);
    if (n < 6)
        return t;
    t.miso = ((p[4] >> 6) & 3) == 1;
    static constexpr double bandwidths[] = {8, 7, 6, 5, 10, 1.712};
    const int bw = (p[4] >> 2) & 0x0f;
    if (bw < 6)
        t.bandwidthMhz = bandwidths[bw];
    static constexpr GuardInterval guards[] = {GuardInterval::G1_32,  GuardInterval::G1_16,   GuardInterval::G1_8,
                                               GuardInterval::G1_4,   GuardInterval::G1_128,  GuardInterval::G19_128,
                                               GuardInterval::G19_256};
    const int gi = p[5] >> 5;
    if (gi < 7)
        t.guardInterval = guards[gi];
    static constexpr TransmissionMode modes[] = {TransmissionMode::T2k, TransmissionMode::T8k,  TransmissionMode::T4k,
                                                 TransmissionMode::T1k, TransmissionMode::T16k, TransmissionMode::T32k};
    const int tm = (p[5] >> 2) & 7;
    if (tm < 6)
        t.transmissionMode = modes[tm];
    const bool tfs = p[5] & 1;
    int pos = 6;
    while (pos + 2 <= n) {
        pos += 2; // cell_id
        if (tfs) {
            if (pos >= n)
                break;
            const int length = p[pos++];
            for (int i = 0; i + 4 <= length && pos + 4 <= n; i += 4, pos += 4)
                t.centreFrequenciesHz << u32(p + pos) * 10;
        } else {
            if (pos + 4 > n)
                break;
            t.centreFrequenciesHz << u32(p + pos) * 10;
            pos += 4;
        }
        if (pos >= n)
            break;
        pos += 1 + p[pos]; // subcells
    }
    return t;
}

TuneRequest toTuneRequest(const SatelliteDelivery &d, int src)
{
    TuneRequest r;
    r.src = src;
    r.freq = d.frequencyKhz / 1000.0;
    r.msys = d.system;
    r.pol = d.polarization;
    if (d.system == DeliverySystem::DvbS2) {
        r.ro = d.rollOff.value_or(RollOff::R035);
        r.mtype = d.modulation.value_or(Modulation::Qpsk);
        r.plts = false;
    }
    r.sr = int(d.symbolRate / 1000);
    r.fec = d.fec;
    return r;
}

TuneRequest toTuneRequest(const CableDelivery &d)
{
    TuneRequest r;
    r.freq = d.frequencyKhz / 1000.0;
    r.msys = DeliverySystem::DvbC;
    r.mtype = d.modulation;
    r.sr = int(d.symbolRate / 1000);
    return r;
}

TuneRequest toTuneRequest(const TerrestrialDelivery &d)
{
    TuneRequest r;
    r.freq = d.frequencyHz / 1e6;
    r.msys = DeliverySystem::DvbT;
    r.bw = d.bandwidthMhz;
    r.tmode = d.transmissionMode;
    r.mtype = d.modulation;
    r.gi = d.guardInterval;
    r.fec = d.codeRate;
    return r;
}

TuneRequest toTuneRequest(const T2Delivery &d, double frequencyMhz)
{
    TuneRequest r;
    r.freq = frequencyMhz;
    r.msys = DeliverySystem::DvbT2;
    r.bw = d.bandwidthMhz.value_or(8);
    r.tmode = d.transmissionMode;
    r.gi = d.guardInterval;
    r.plp = d.plpId;
    r.t2id = d.t2SystemId;
    r.sm = d.miso;
    return r;
}

// ---- Tables ----

bool ElementaryStream::isAit() const
{
    return streamType == 0x05 && findDescriptor(descriptors, Tag::ApplicationSignalling);
}

bool Service::isTv() const
{
    switch (serviceType) {
    case 0x01: case 0x11: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1A: case 0x1B:
    case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x20:
        return true;
    default:
        return false;
    }
}

bool Service::isRadio() const
{
    return serviceType == 0x02 || serviceType == 0x07 || serviceType == 0x0A;
}

bool Service::isHd() const
{
    switch (serviceType) {
    case 0x11: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x20:
        return true;
    default:
        return false;
    }
}

std::optional<Pat> parsePat(const Section &s)
{
    if (s.tableId() != TableId::Pat || !s.longForm())
        return std::nullopt;
    Pat pat;
    pat.transportStreamId = s.tableIdExtension();
    pat.version = s.version();
    const uchar *p = s.payload();
    for (int i = 0; i + 4 <= s.payloadSize(); i += 4) {
        const quint16 number = u16(p + i);
        const quint16 pid = u16(p + i + 2) & 0x1fff;
        if (number == 0)
            pat.nitPid = pid;
        else
            pat.programs.append({number, pid});
    }
    return pat;
}

std::optional<Pmt> parsePmt(const Section &s)
{
    if (s.tableId() != TableId::Pmt || !s.longForm() || s.payloadSize() < 4)
        return std::nullopt;
    Pmt pmt;
    pmt.programNumber = s.tableIdExtension();
    pmt.version = s.version();
    const uchar *p = s.payload();
    const uchar *end = p + s.payloadSize();
    pmt.pcrPid = u16(p) & 0x1fff;
    p += 2;
    if (!readDescriptorLoop(p, end, pmt.descriptors))
        return std::nullopt;
    pmt.scrambled = findDescriptor(pmt.descriptors, Tag::Ca) != nullptr;
    while (end - p >= 5) {
        const quint8 type = p[0];
        const quint16 pid = u16(p + 1) & 0x1fff;
        p += 3;
        DescriptorList descriptors;
        if (!readDescriptorLoop(p, end, descriptors))
            return std::nullopt;
        if (findDescriptor(descriptors, Tag::Ca))
            pmt.scrambled = true;
        pmt.streams.append(describeStream(type, pid, std::move(descriptors)));
    }
    return pmt;
}

std::optional<Sdt> parseSdt(const Section &s)
{
    if ((s.tableId() != TableId::SdtActual && s.tableId() != TableId::SdtOther) || !s.longForm()
        || s.payloadSize() < 3)
        return std::nullopt;
    Sdt sdt;
    sdt.actual = s.tableId() == TableId::SdtActual;
    sdt.transportStreamId = s.tableIdExtension();
    sdt.version = s.version();
    const uchar *p = s.payload();
    const uchar *end = p + s.payloadSize();
    sdt.originalNetworkId = u16(p);
    p += 3;
    while (end - p >= 5) {
        Service service;
        service.serviceId = u16(p);
        service.eitSchedule = p[2] & 0x02;
        service.eitPresentFollowing = p[2] & 0x01;
        service.runningStatus = p[3] >> 5;
        service.freeCaMode = p[3] & 0x10;
        p += 3;
        DescriptorList descriptors;
        if (!readDescriptorLoop(p, end, descriptors))
            return std::nullopt;
        if (const Descriptor *d = findDescriptor(descriptors, Tag::Service); d && d->data.size() >= 3) {
            const uchar *q = bytes(*d);
            const int n = int(d->data.size());
            service.serviceType = q[0];
            const int providerLength = q[1];
            if (2 + providerLength < n) {
                service.providerName = decodeText(reinterpret_cast<const char *>(q + 2), providerLength);
                const int nameLength = q[2 + providerLength];
                if (3 + providerLength + nameLength <= n)
                    service.name = decodeText(reinterpret_cast<const char *>(q + 3 + providerLength), nameLength);
            }
        }
        sdt.services.append(service);
    }
    return sdt;
}

std::optional<Nit> parseNit(const Section &s)
{
    if ((s.tableId() != TableId::NitActual && s.tableId() != TableId::NitOther) || !s.longForm())
        return std::nullopt;
    Nit nit;
    nit.actual = s.tableId() == TableId::NitActual;
    nit.networkId = s.tableIdExtension();
    nit.version = s.version();
    const uchar *p = s.payload();
    const uchar *end = p + s.payloadSize();
    if (!readDescriptorLoop(p, end, nit.descriptors))
        return std::nullopt;
    if (const Descriptor *d = findDescriptor(nit.descriptors, Tag::NetworkName))
        nit.networkName = decodeText(d->data);
    if (end - p < 2)
        return std::nullopt;
    const int loopLength = (p[0] & 0x0f) << 8 | p[1];
    p += 2;
    if (end - p > loopLength)
        end = p + loopLength;
    while (end - p >= 6) {
        TransportStream ts;
        ts.transportStreamId = u16(p);
        ts.originalNetworkId = u16(p + 2);
        p += 4;
        if (!readDescriptorLoop(p, end, ts.descriptors))
            return std::nullopt;
        for (const Descriptor &d : ts.descriptors) {
            const uchar *q = bytes(d);
            const int n = int(d.data.size());
            switch (d.tag) {
            case Tag::SatelliteDelivery:
                if (auto v = parseSatelliteDelivery(d))
                    ts.delivery = *v;
                break;
            case Tag::CableDelivery:
                if (auto v = parseCableDelivery(d))
                    ts.delivery = *v;
                break;
            case Tag::TerrestrialDelivery:
                if (auto v = parseTerrestrialDelivery(d))
                    ts.delivery = *v;
                break;
            case Tag::Extension:
                // A T2 descriptor wins over the terrestrial one some networks send as well.
                if (auto v = parseT2Delivery(d))
                    ts.delivery = *v;
                break;
            case Tag::ServiceList:
                for (int i = 0; i + 3 <= n; i += 3)
                    ts.services.append({u16(q + i), q[i + 2]});
                break;
            case Tag::LogicalChannel:
                for (int i = 0; i + 4 <= n; i += 4)
                    ts.logicalChannels.append({u16(q + i), quint16(u16(q + i + 2) & 0x3ff), bool(q[i + 2] & 0x80)});
                break;
            default:
                break;
            }
        }
        nit.transportStreams.append(ts);
    }
    return nit;
}

std::optional<Eit> parseEit(const Section &s)
{
    const quint8 table = s.tableId();
    if (table < TableId::EitPfActual || table > TableId::EitScheduleLast || !s.longForm() || s.payloadSize() < 6)
        return std::nullopt;
    Eit eit;
    eit.tableId = table;
    eit.serviceId = s.tableIdExtension();
    eit.version = s.version();
    eit.sectionNumber = s.sectionNumber();
    const uchar *p = s.payload();
    const uchar *end = p + s.payloadSize();
    eit.transportStreamId = u16(p);
    eit.originalNetworkId = u16(p + 2);
    p += 6;
    while (end - p >= 12) {
        Event e;
        e.eventId = u16(p);
        e.start = decodeMjdTime(p + 2);
        e.durationSeconds = qMax(0, decodeBcdDuration(p + 7));
        e.runningStatus = p[10] >> 5;
        e.freeCaMode = p[10] & 0x10;
        p += 10;
        DescriptorList descriptors;
        if (!readDescriptorLoop(p, end, descriptors))
            return std::nullopt;
        QByteArray extended;
        for (const Descriptor &d : descriptors) {
            const uchar *q = bytes(d);
            const int n = int(d.data.size());
            switch (d.tag) {
            case Tag::ShortEvent: {
                if (n < 5 || !e.name.isEmpty())
                    break;
                e.language = language(q);
                const int nameLength = q[3];
                if (4 + nameLength >= n)
                    break;
                e.name = decodeText(reinterpret_cast<const char *>(q + 4), nameLength);
                const int textLength = q[4 + nameLength];
                if (5 + nameLength + textLength <= n)
                    e.shortText = decodeText(reinterpret_cast<const char *>(q + 5 + nameLength), textLength);
                break;
            }
            case Tag::ExtendedEvent: {
                if (n < 6)
                    break;
                // Number, language, the items (skipped), then the text.
                const int pos = 5 + q[4];
                if (pos >= n)
                    break;
                const int length = q[pos];
                if (pos + 1 + length > n)
                    break;
                QByteArray chunk(reinterpret_cast<const char *>(q + pos + 1), length);
                // Each part repeats the character table byte; keep only the first.
                if (!extended.isEmpty() && !chunk.isEmpty() && uchar(chunk.at(0)) < 0x20) {
                    const int skip = uchar(chunk.at(0)) == 0x10 ? 3 : (uchar(chunk.at(0)) == 0x1F ? 2 : 1);
                    chunk.remove(0, qMin(skip, int(chunk.size())));
                }
                extended += chunk;
                break;
            }
            case Tag::Content:
                for (int i = 0; i + 2 <= n; i += 2)
                    e.contentNibbles << q[i];
                break;
            case Tag::ParentalRating:
                for (int i = 0; i + 4 <= n; i += 4) {
                    if (q[i + 3] >= 0x01 && q[i + 3] <= 0x0F) {
                        e.minimumAge = q[i + 3] + 3;
                        break;
                    }
                }
                break;
            default:
                break;
            }
        }
        if (!extended.isEmpty())
            e.extendedText = decodeText(extended);
        eit.events.append(e);
    }
    return eit;
}

std::optional<TimeInfo> parseTime(const Section &s)
{
    if (s.tableId() != TableId::Tdt && s.tableId() != TableId::Tot)
        return std::nullopt;
    if (s.payloadSize() < 5)
        return std::nullopt;
    TimeInfo info;
    const uchar *p = s.payload();
    info.utc = decodeMjdTime(p);
    if (!info.utc.isValid())
        return std::nullopt;
    if (s.tableId() == TableId::Tdt)
        return info;
    info.fromTot = true;
    const uchar *end = p + s.payloadSize();
    p += 5;
    DescriptorList descriptors;
    if (!readDescriptorLoop(p, end, descriptors))
        return info;
    for (const Descriptor &d : descriptors) {
        if (d.tag != Tag::LocalTimeOffset)
            continue;
        const uchar *q = bytes(d);
        for (int i = 0; i + 13 <= int(d.data.size()); i += 13) {
            TimeOffset o;
            o.country = QString::fromLatin1(reinterpret_cast<const char *>(q + i), 3);
            o.region = q[i + 3] >> 2;
            const int sign = (q[i + 3] & 1) ? -1 : 1;
            o.offsetMinutes = sign * int(bcdDigits(q + i + 4, 2) * 60 + bcdDigits(q + i + 5, 2));
            o.nextChange = decodeMjdTime(q + i + 6);
            o.nextOffsetMinutes = sign * int(bcdDigits(q + i + 11, 2) * 60 + bcdDigits(q + i + 12, 2));
            info.offsets.append(o);
        }
    }
    return info;
}

std::optional<Ait> parseAit(const Section &s)
{
    if (s.tableId() != TableId::Ait || !s.longForm())
        return std::nullopt;
    Ait ait;
    ait.pid = s.pid;
    ait.test = s.tableIdExtension() & 0x8000;
    ait.applicationType = s.tableIdExtension() & 0x7fff;
    ait.version = s.version();
    const uchar *p = s.payload();
    const uchar *end = p + s.payloadSize();
    DescriptorList common;
    if (!readDescriptorLoop(p, end, common) || end - p < 2)
        return std::nullopt;
    const int loopLength = (p[0] & 0x0f) << 8 | p[1];
    p += 2;
    if (end - p < loopLength)
        return std::nullopt;
    end = p + loopLength;
    while (end - p >= 9) {
        Application app;
        app.organisationId = u32(p);
        app.applicationId = u16(p + 4);
        app.control = p[6];
        p += 7;
        DescriptorList descriptors;
        if (!readDescriptorLoop(p, end, descriptors))
            return std::nullopt;
        QByteArray base;
        QByteArray path;
        // An application's own transport comes before the common one.
        for (const Descriptor &d : descriptors + common) {
            const uchar *q = bytes(d);
            const int n = int(d.data.size());
            switch (d.tag) {
            case AitTag::Application:
                // The profiles, five bytes each, then flags and the priority.
                if (n >= 1 && q[0] + 3 <= n)
                    app.priority = q[q[0] + 2];
                break;
            case AitTag::ApplicationName:
                if (n >= 4 && 4 + q[3] <= n && app.name.isEmpty())
                    app.name = decodeText(d.data.constData() + 4, q[3]);
                break;
            case AitTag::TransportProtocol:
                if (n >= 4 && u16(q) == ProtocolHttp && 4 + q[3] <= n && base.isEmpty())
                    base = d.data.mid(4, q[3]);
                break;
            case AitTag::SimpleLocation:
                if (path.isEmpty())
                    path = d.data;
                break;
            default:
                break;
            }
        }
        if (!base.isEmpty())
            app.url = QString::fromUtf8(base + path);
        ait.applications.append(app);
    }
    return ait;
}

}
