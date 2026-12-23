// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/satip_export.h>

#include <QList>
#include <QPair>
#include <QString>
#include <QStringView>

#include <optional>

namespace satip {

enum class DeliverySystem { DvbS, DvbS2, DvbT, DvbT2, DvbC, DvbC2 };
enum class Polarization { Horizontal, Vertical, CircularLeft, CircularRight };
enum class RollOff { R035, R025, R020 };
enum class Modulation { Qpsk, Psk8, Qam16, Qam32, Qam64, Qam128, Qam256 };
enum class Fec { F12, F23, F34, F56, F78, F89, F35, F45, F910 };
enum class TransmissionMode { T1k, T2k, T4k, T8k, T16k, T32k };
enum class GuardInterval { G1_4, G1_8, G1_16, G1_32, G1_128, G19_128, G19_256 };

// Values as they appear in a query ("dvbs2", "8psk", "910", ...).
SATIP_EXPORT QString toQueryValue(DeliverySystem v);
SATIP_EXPORT QString toQueryValue(Polarization v);
SATIP_EXPORT QString toQueryValue(RollOff v);
SATIP_EXPORT QString toQueryValue(Modulation v);
SATIP_EXPORT QString toQueryValue(Fec v);
SATIP_EXPORT QString toQueryValue(TransmissionMode v);
SATIP_EXPORT QString toQueryValue(GuardInterval v);

SATIP_EXPORT std::optional<DeliverySystem> parseDeliverySystem(QStringView s);
SATIP_EXPORT std::optional<Polarization> parsePolarization(QStringView s);
SATIP_EXPORT std::optional<RollOff> parseRollOff(QStringView s);
SATIP_EXPORT std::optional<Modulation> parseModulation(QStringView s);
SATIP_EXPORT std::optional<Fec> parseFec(QStringView s);
SATIP_EXPORT std::optional<TransmissionMode> parseTransmissionMode(QStringView s);
SATIP_EXPORT std::optional<GuardInterval> parseGuardInterval(QStringView s);

SATIP_EXPORT bool isSatellite(DeliverySystem s);
SATIP_EXPORT bool isTerrestrial(DeliverySystem s);
SATIP_EXPORT bool isCable(DeliverySystem s);

// Formats a number the way queries want it: C locale, no trailing zeros.
SATIP_EXPORT QString formatQueryNumber(double value);

struct SATIP_EXPORT PidList
{
    enum class Mode { List, All, None };

    Mode mode = Mode::List;
    QList<quint16> pids;

    static PidList all() { return {Mode::All, {}}; }
    static PidList none() { return {Mode::None, {}}; }
    static PidList of(QList<quint16> pids) { return {Mode::List, std::move(pids)}; }

    QString toQueryValue() const;
    static std::optional<PidList> parse(QStringView s);

    bool operator==(const PidList &o) const { return mode == o.mode && pids == o.pids; }
    bool operator!=(const PidList &o) const { return !(*this == o); }
};

// A SAT>IP query (spec 3.5.11, Appendix C and D). Every attribute is optional,
// because a stream can be defined over several requests.
struct SATIP_EXPORT TuneRequest
{
    std::optional<int> src;
    std::optional<int> fe;
    std::optional<double> freq; // MHz
    std::optional<DeliverySystem> msys;

    // DVB-S/S2
    std::optional<Polarization> pol;
    std::optional<RollOff> ro;
    std::optional<bool> plts;
    std::optional<Fec> fec; // also DVB-T/T2

    std::optional<Modulation> mtype; // all systems
    std::optional<int> sr;           // kSym/s, DVB-S/S2 and DVB-C

    // DVB-T/T2, and bw for DVB-C2
    std::optional<double> bw; // MHz
    std::optional<TransmissionMode> tmode;
    std::optional<GuardInterval> gi;
    std::optional<int> plp; // also DVB-C2
    std::optional<int> t2id;
    std::optional<bool> sm; // true is MISO

    // DVB-C/C2
    std::optional<int> c2tft;
    std::optional<int> ds;
    std::optional<bool> specinv;

    std::optional<PidList> pids;
    std::optional<QList<quint16>> addpids;
    std::optional<QList<quint16>> delpids;

    // Attributes this version does not know, kept so they survive a round trip.
    QList<QPair<QString, QString>> unknown;

    // For DVB-S the spec requires ro=0.35, mtype=qpsk and plts=off; toQuery()
    // always writes those, whatever the fields hold.
    QString toQuery() const;
    static std::optional<TuneRequest> fromQuery(QStringView query, QString *error = nullptr);

    // Empty when the request can be sent, otherwise what is wrong with it.
    QString validate() const;

    bool operator==(const TuneRequest &o) const;
    bool operator!=(const TuneRequest &o) const { return !(*this == o); }
};

}
