import Foundation
import CoreFoundation

struct Quota: Codable, Equatable {
    var provider: String
    var id: String
    var label: String
    var percent: Int?
    var amount: Int? = nil
    var resetsAt: Int?
    var observed: Int

    func remaining(now: Int) -> Int? {
        if let resetsAt, resetsAt <= now { return nil }
        return percent
    }

    func alertKey(now: Int) -> String? {
        guard now - observed < 900, let resetsAt, resetsAt > now, let percent, percent <= 20 else { return nil }
        return "\(provider)/\(id)/\(resetsAt)"
    }
}

let providerNames = ["Claude", "Codex", "Antigravity"]
var epoch: Int { Int(Date().timeIntervalSince1970) }

func object(_ data: Data) -> [String: Any]? { (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] }

private func asNumber(_ value: Any?) -> Double? {
    guard let value = value as? NSNumber, CFGetTypeID(value) != CFBooleanGetTypeID(), value.doubleValue.isFinite else { return nil }
    return value.doubleValue
}

private func integer(_ value: Any?) -> Int? {
    guard let number = asNumber(value), number >= 0 && number <= Double(Int32.max) else { return nil }
    return Int(number)
}

private func percent(_ value: Any?, scale: Double = 1, invert: Bool = false) -> Int? {
    guard let number = asNumber(value) else { return nil }
    let scaled = number * scale
    guard (0...100).contains(scaled) else { return nil }
    return Int((invert ? 100 - scaled : scaled).rounded())
}

private func epochDate(_ value: Any?) -> Int? {
    if let secs = integer(value) { return secs }
    guard let text = value as? String else { return nil }
    let iso = ISO8601DateFormatter()
    if let date = iso.date(from: text) { return Int(date.timeIntervalSince1970) }
    iso.formatOptions.insert(.withFractionalSeconds)
    return iso.date(from: text).map { Int($0.timeIntervalSince1970) }
}

func parseClaude(_ input: [String: Any], now: Int) -> [Quota] {
    let limits = input["rate_limits"] as? [String: Any] ?? [:]
    return [("five_hour", "5 hours"), ("seven_day", "7 days"), ("spend_limit", "Spend limit")].compactMap { id, name in
        guard let data = limits[id] as? [String: Any] else { return nil }
        return Quota(provider: "Claude", id: id, label: name,
                     percent: percent(data["used_percentage"], invert: true), resetsAt: epochDate(data["resets_at"]), observed: now)
    }
}

func parseAntigravity(_ input: [String: Any], now: Int) -> [Quota] {
    let limits = input["quota"] as? [String: [String: Any]] ?? [:]
    return limits.keys.sorted().compactMap { id in
        guard let data = limits[id] else { return nil }
        let disabled = data["disabled"] as? Bool == true
        return Quota(provider: "Antigravity", id: id,
                     label: id.replacingOccurrences(of: "-", with: " ").replacingOccurrences(of: "_", with: " ").capitalized,
                     percent: disabled ? nil : percent(data["remaining_fraction"], scale: 100),
                     amount: disabled ? nil : integer(data["remaining_amount"]),
                     resetsAt: epochDate(data["reset_time"]) ?? integer(data["reset_in_seconds"]).map { now + $0 }, observed: now)
    }
}

func parseCodex(_ input: [String: Any], now: Int) -> [Quota] {
    var buckets = input["rateLimitsByLimitId"] as? [String: [String: Any]] ?? [:]
    if let limit = input["rateLimits"] as? [String: Any] {
        let key = limit["limitId"] as? String ?? "codex"
        if buckets[key] == nil { buckets[key] = limit }
    }
    return buckets.keys.sorted().flatMap { id -> [Quota] in
        guard let bucket = buckets[id] else { return [] }
        return ["primary", "secondary"].compactMap { window in
            guard let data = bucket[window] as? [String: Any] else { return nil }
            let label = bucket["limitName"] as? String ?? (id == "codex" ? "" : id)
            let length = integer(data["windowDurationMins"]).map { mins in
                mins > 0 && mins % 1440 == 0 ? "\(mins / 1440)d" : mins > 0 && mins % 60 == 0 ? "\(mins / 60)h" : "\(mins)m"
            } ?? window.capitalized
            return Quota(provider: "Codex", id: "\(id)/\(window)", label: [label, length].filter { !$0.isEmpty }.joined(separator: " "),
                         percent: percent(data["usedPercent"], invert: true), resetsAt: epochDate(data["resetsAt"]), observed: now)
        }
    }
}

struct Playback: Codable { var playing: Bool; var observed: Int }

struct LocalStore {
    let directory: URL

    static let standard = LocalStore(directory: FileManager.default.homeDirectoryForCurrentUser
        .appendingPathComponent("Library/Application Support/CrowPanel Thumb", isDirectory: true))

    func write<T: Encodable>(_ value: T, name: String) throws {
        let fm = FileManager.default
        try fm.createDirectory(at: directory, withIntermediateDirectories: true,
                               attributes: [.posixPermissions: 0o700])
        let data = try JSONEncoder().encode(value)
        let file = directory.appendingPathComponent(name)
        try data.write(to: file, options: .atomic)
        try fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: file.path)
    }

    func read<T: Decodable>(_ type: T.Type, name: String) -> T? {
        let file = directory.appendingPathComponent(name)
        guard let data = try? Data(contentsOf: file), data.count < 524_288 else { return nil }
        return try? JSONDecoder().decode(type, from: data)
    }
}

func findExecutable(_ name: String) -> String? {
    let home = FileManager.default.homeDirectoryForCurrentUser.path
    let roots = ["\(home)/.local/bin", "/opt/homebrew/bin", "/usr/local/bin", "/usr/bin", "\(home)/.cargo/bin"]
        + (ProcessInfo.processInfo.environment["PATH"] ?? "").split(separator: ":").map(String.init).filter { $0.hasPrefix("/") }
    return roots.map { "\($0)/\(name)" }.first { FileManager.default.isExecutableFile(atPath: $0) }
}

func codexQuota(_ executable: String) -> [Quota]? {
    let process = Process(), input = Pipe(), output = Pipe()
    process.executableURL = URL(fileURLWithPath: executable)
    process.arguments = ["app-server", "--listen", "stdio://"]
    process.standardInput = input
    process.standardOutput = output
    process.standardError = FileHandle.nullDevice
    do { try process.run() } catch { return nil }
    defer { if process.isRunning { process.terminate() }; try? input.fileHandleForWriting.close() }
    DispatchQueue.global().asyncAfter(deadline: .now() + 12) { [weak process] in
        if let process, process.isRunning { process.terminate() }
    }
    func send(_ json: String) -> Bool {
        do { try input.fileHandleForWriting.write(contentsOf: Data((json + "\n").utf8)); return true }
        catch { return false }
    }
    guard send(#"{"id":1,"method":"initialize","params":{"clientInfo":{"name":"crowpanel_thumb","title":"CrowPanel Thumb","version":"0.2.0"}}}"#) else { return nil }
    var bytes = Data()
    let start = Date()
    while Date().timeIntervalSince(start) < 12 {
        let incoming = output.fileHandleForReading.availableData
        if incoming.isEmpty { return nil }
        bytes.append(incoming)
        while let end = bytes.firstIndex(of: 10) {
            let line = Data(bytes[..<end]); bytes.removeSubrange(...end)
            guard let reply = object(line), let id = reply["id"] as? Int else { continue }
            if id == 1 {
                guard reply["error"] == nil, send(#"{"method":"initialized"}"#),
                      send(#"{"id":2,"method":"account/rateLimits/read"}"#) else { return nil }
            } else if id == 2 {
                guard let result = reply["result"] as? [String: Any] else { return nil }
                return parseCodex(result, now: epoch)
            }
        }
        if bytes.count > 524_288 { return nil }
    }
    return nil
}
