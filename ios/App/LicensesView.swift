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
    qsatip links Qt statically. To use a changed Qt, get the source of qsatip, build the core against \
    that Qt with ios/build-core.sh and build the app in Xcode; the README says how.
    """

private let fromMPVKit = "from MPVKit 1.1.1"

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
    LicensedPart(name: "FFmpeg", version: "n9.1", license: "LGPL-2.1-or-later",
                 source: "https://github.com/FFmpeg/FFmpeg/tree/n9.1", files: ["ffmpeg", "LGPL-2.1"]),
    LicensedPart(name: "mpv", version: "0.42.0", license: "LGPL-2.1-or-later",
                 source: "https://github.com/mpv-player/mpv/tree/v0.42.0", files: ["mpv", "LGPL-2.1"]),
    LicensedPart(name: "MPVKit", version: "1.1.1", license: "LGPL-3.0",
                 source: "https://github.com/mpvkit/MPVKit/tree/1.1.1",
                 note: "Builds of mpv, FFmpeg and the libraries below, as the app uses them.",
                 files: ["LGPL-3.0", "GPL-3.0"]),
    LicensedPart(name: "libplacebo", version: "7.387.0", license: "LGPL-2.1-or-later",
                 source: "https://code.videolan.org/videolan/libplacebo", files: ["LGPL-2.1"]),
    LicensedPart(name: "libass", version: "0.17.5", license: "ISC",
                 source: "https://github.com/libass/libass", files: ["libass"]),
    LicensedPart(name: "FreeType", version: "2.14.3", license: "FTL",
                 source: "https://freetype.org",
                 note: "Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved.",
                 files: ["freetype", "freetype-ftl"]),
    LicensedPart(name: "HarfBuzz", version: "14.2.0", license: "MIT (Old MIT)",
                 source: "https://github.com/harfbuzz/harfbuzz", files: ["harfbuzz"]),
    LicensedPart(name: "GNU FriBidi", version: "1.0.16", license: "LGPL-2.1-or-later",
                 source: "https://github.com/fribidi/fribidi", files: ["LGPL-2.1"]),
    LicensedPart(name: "libunibreak", version: "6.1", license: "Zlib",
                 source: "https://github.com/adah1972/libunibreak", files: ["libunibreak"]),
    LicensedPart(name: "dav1d", version: fromMPVKit, license: "BSD-2-Clause",
                 source: "https://code.videolan.org/videolan/dav1d", files: ["dav1d"]),
    LicensedPart(name: "uavs3d", version: fromMPVKit, license: "BSD-3-Clause",
                 source: "https://github.com/uavs3/uavs3d", files: ["uavs3d"]),
    LicensedPart(name: "Little CMS", version: "2.17", license: "MIT",
                 source: "https://github.com/mm2/Little-CMS", files: ["lcms2"]),
    LicensedPart(name: "libdovi", version: fromMPVKit, license: "MIT",
                 source: "https://github.com/quietvoid/dovi_tool", files: ["libdovi"]),
    LicensedPart(name: "libbluray", version: "1.4.0", license: "LGPL-2.1-or-later",
                 source: "https://code.videolan.org/videolan/libbluray", files: ["LGPL-2.1"]),
    LicensedPart(name: "uchardet", version: "0.0.8", license: "MPL-1.1 or GPL-2.0-or-later or LGPL-2.1-or-later",
                 source: "https://gitlab.freedesktop.org/uchardet/uchardet", files: ["uchardet"]),
    LicensedPart(name: "OpenSSL", version: "3.3.5", license: "Apache-2.0",
                 source: "https://github.com/openssl/openssl", files: ["Apache-2.0"]),
    LicensedPart(name: "GnuTLS", version: "3.8.11", license: "LGPL-2.1-or-later",
                 source: "https://gitlab.com/gnutls/gnutls", files: ["LGPL-2.1"]),
    LicensedPart(name: "GNU Nettle", version: "3.10", license: "LGPL-3.0-or-later or GPL-2.0-or-later",
                 source: "https://www.lysator.liu.se/~nisse/nettle/", files: ["LGPL-3.0", "GPL-3.0", "GPL-2.0"]),
    LicensedPart(name: "GNU MP", version: "6.2.1", license: "LGPL-3.0-or-later or GPL-2.0-or-later",
                 source: "https://gmplib.org", files: ["LGPL-3.0", "GPL-3.0", "GPL-2.0"]),
    LicensedPart(name: "MoltenVK", version: fromMPVKit, license: "Apache-2.0",
                 source: "https://github.com/KhronosGroup/MoltenVK",
                 note: "With SPIRV-Cross, also under the Apache License 2.0.", files: ["Apache-2.0"]),
    LicensedPart(name: "shaderc", version: "2025.5", license: "Apache-2.0",
                 source: "https://github.com/google/shaderc",
                 note: "With glslang (licences below) and SPIRV-Tools (Apache License 2.0).",
                 files: ["Apache-2.0", "glslang"]),
]

private let dataParts: [LicensedPart] = [
    LicensedPart(name: "dtv-scan-tables", version: "snapshot of 2026-06-28", license: "GPL-2.0 and LGPL-2.1",
                 source: "https://git.linuxtv.org/dtv-scan-tables.git",
                 note: "Tuning data for the channel search.", files: ["GPL-2.0", "LGPL-2.1"]),
]

private let appPart = LicensedPart(
    name: "qsatip and libsatip", version: "", license: "GPL-3.0-or-later",
    source: "https://github.com/issue/qsatip", note: "Copyright 2026 Baris Altuncay.", files: ["GPL-3.0"])

struct LicensesView: View {
    var body: some View {
        List {
            Section {
                row(appPart)
            } footer: {
                Text("qsatip is free software: you can share and change it under the GNU General Public License, version 3 or later.")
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
