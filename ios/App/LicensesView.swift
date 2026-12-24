// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

/// A part of the app from elsewhere, with its licence texts in the
/// licenses folder of the app bundle.
struct LicensedPart: Identifiable {
    let name: String
    let version: String
    let license: String
    let source: String
    var note: String?
    let files: [String]

    var id: String { name }
}

private let qtNote = """
    QSatIP links Qt statically. To use a changed Qt, get the source of QSatIP, build the core against \
    that Qt with ios/build-core.sh and build the app in Xcode; the README says how.
    """


private let qtParts: [LicensedPart] = [
    LicensedPart(name: "Qt Core, Qt Network, Qt SQL", version: "6.12.1", license: "LGPL-3.0-only",
                 source: "https://download.qt.io/archive/qt/6.12/6.12.1/single/qt-everywhere-src-6.12.1.tar.xz",
                 note: qtNote, files: ["LGPL-3.0", "GPL-3.0"]),
] + [
    ("BLAKE2", "blake2"), ("Double Conversion", "doubleconversion"), ("Easing Equations", "easing"),
    ("forkfd", "forkfd"), ("MD4", "md4"), ("MD5", "md5"), ("PCRE2", "pcre2"), ("PCRE2 sljit", "pcre2-sljit"),
    ("Core Foundation event dispatcher", "qeventdispatcher-cf"), ("SHA-384, SHA-512 (RFC 6234)", "rfc6234"),
    ("SHA-1", "sha1"), ("SHA-3 endian", "sha3-endian"), ("SHA-3 Keccak", "sha3-keccak"), ("SipHash", "siphash"),
    ("Apache Tika MIME types", "tika-mimetypes"), ("TinyCBOR", "tinycbor"), ("tl::expected", "tlexpected"),
    ("Unicode Character Database", "unicode-character-database"), ("Unicode CLDR", "unicode-cldr"),
    ("zlib", "zlib"), ("libpsl", "libpsl"), ("Public Suffix List", "psl-data"), ("SQLite", "sqlite"),
].map { name, file in
    LicensedPart(name: name, version: "in Qt 6.12.1", license: "see text", source: "", files: ["qt-" + file])
}

private let playbackParts: [LicensedPart] = [
    LicensedPart(name: "FFmpeg", version: "9.1", license: "LGPL-2.1-or-later",
                 source: "https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz",
                 note: "Built without its GPL parts and linked statically, by ios/build-core.sh. To use a changed FFmpeg, build the core with it and build the app in Xcode; the README says how.",
                 files: ["ffmpeg", "LGPL-2.1"]),
]

private let dataParts: [LicensedPart] = [
    LicensedPart(name: "dtv-scan-tables", version: "snapshot of 2026-06-28", license: "GPL-2.0 and LGPL-2.1",
                 source: "https://git.linuxtv.org/dtv-scan-tables.git",
                 note: "Tuning data for the channel search.", files: ["GPL-2.0", "LGPL-2.1"]),
]

private let appPart = LicensedPart(
    name: "QSatIP and libsatip", version: "", license: "GPL-3.0-or-later",
    source: "https://github.com/issue/qsatip", note: "Copyright 2026 Baris Altuncay.", files: ["GPL-3.0"])

struct LicensesView: View {
    var body: some View {
        List {
            Section {
                row(appPart)
            } footer: {
                Text("QSatIP is free software: you can share and change it under the GNU General Public License, version 3 or later.")
            }
            Section {
                ForEach(qtParts) { row($0) }
            } header: {
                Text("Qt")
            } footer: {
                Text(qtNote)
            }
            Section("Playback") {
                ForEach(playbackParts) { row($0) }
            }
            Section("Data") {
                ForEach(dataParts) { row($0) }
            }
        }
        .navigationTitle("Licenses")
        .navigationBarTitleDisplayMode(.inline)
    }

    private func row(_ part: LicensedPart) -> some View {
        NavigationLink {
            LicenseView(part: part)
        } label: {
            VStack(alignment: .leading, spacing: 2) {
                Text(part.name)
                Text([part.version, part.license].filter { !$0.isEmpty && $0 != "see text" }.joined(separator: " · "))
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
        }
    }
}

struct LicenseView: View {
    let part: LicensedPart

    /// The texts break their lines for 80 columns; a phone wraps them better
    /// itself. Paragraphs, list items and underlines stay as they are.
    static func reflow(_ text: String) -> String {
        var out: [String] = []
        var paragraph = ""
        func flush() {
            if !paragraph.isEmpty { out.append(paragraph) }
            paragraph = ""
        }
        for raw in text.replacingOccurrences(of: "\r", with: "").components(separatedBy: "\n") {
            let line = raw.trimmingCharacters(in: .whitespaces)
            if line.isEmpty {
                flush()
                out.append("")
                continue
            }
            let underline = line.allSatisfy { "-=*_".contains($0) }
            let item = line.first.map { "-*•(|".contains($0) } == true
                || line.range(of: #"^([0-9]+|[a-z])[.)] "#, options: .regularExpression) != nil
            if underline || item {
                flush()
            }
            if underline {
                out.append(line)
                continue
            }
            paragraph += paragraph.isEmpty ? line : " " + line
        }
        flush()
        return out.joined(separator: "\n").replacingOccurrences(of: #"\n{3,}"#, with: "\n\n", options: .regularExpression)
            .replacingOccurrences(of: #" {2,}"#, with: " ", options: .regularExpression)
    }
    @State private var texts: [(name: String, text: String)] = []

    var body: some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: 16) {
                if part.license != "see text" {
                    LabeledContent("License", value: part.license)
                }
                if !part.version.isEmpty {
                    LabeledContent("Version", value: part.version)
                }
                if let url = URL(string: part.source), !part.source.isEmpty {
                    Link("Source code", destination: url)
                }
                if let note = part.note {
                    Text(note)
                        .font(.callout)
                }
                ForEach(texts, id: \.name) { item in
                    Divider()
                    Text(item.text)
                        .font(.footnote)
                        .textSelection(.enabled)
                }
            }
            .padding()
        }
        .navigationTitle(part.name)
        .navigationBarTitleDisplayMode(.inline)
        .task {
            texts = part.files.compactMap { name in
                guard let url = Bundle.main.url(forResource: name, withExtension: "txt", subdirectory: "licenses"),
                      let text = try? String(contentsOf: url, encoding: .utf8) else { return nil }
                return (name, Self.reflow(text))
            }
        }
    }
}
