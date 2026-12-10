import AppKit
import Darwin
import Foundation

let version = "0.3.0"
let store = LocalStore.standard

// Hooks and Chrome run this same executable in short-lived, non-GUI modes.
func runStatusHook(_ provider: String) {
    guard let data = try? FileHandle.standardInput.readToEnd(), data.count < 524_288, let json = object(data) else { return }
    let limits = provider == "Claude" ? parseClaude(json, now: epoch) : parseAntigravity(json, now: epoch)
    // An early CLI render without quota does not replace a previous real observation.
    if !limits.isEmpty { try? store.write(limits, name: "\(provider).json") }
    let status = limits.first.flatMap { $0.remaining(now: epoch) }.map { " · \($0)% left" } ?? ""
    print("\(provider)\(status)")
}

func exactRead(_ count: Int) -> Data? {
    var data = Data()
    while data.count < count {
        guard let chunk = try? FileHandle.standardInput.read(upToCount: count - data.count), !chunk.isEmpty else { return nil }
        data.append(chunk)
    }
    return data
}

func runChromeHost() {
    while let header = exactRead(4) {
        let bytes = Array(header)
        let length = Int(bytes[0]) | (Int(bytes[1]) << 8) | (Int(bytes[2]) << 16) | (Int(bytes[3]) << 24)
        guard (2...512).contains(length), let data = exactRead(length), let json = object(data),
              let playing = json["playing"] as? Bool else { return }
        try? store.write(Playback(playing: playing, observed: epoch), name: "YouTubeMusic.json")
        let response = Data(#"{"ok":true}"#.utf8)
        var size = UInt32(response.count).littleEndian
        let prefix = withUnsafeBytes(of: &size) { Data($0) }
        do { try FileHandle.standardOutput.write(contentsOf: prefix + response) }
        catch { return }
    }
}

signal(SIGPIPE, SIG_IGN)
let args = CommandLine.arguments
if args.count > 1 {
    switch args[1] {
    case "claude-hook": runStatusHook("Claude")
    case "antigravity-hook": runStatusHook("Antigravity")
    case "codex-check":
        guard let codex = findExecutable("codex"), let quotas = codexQuota(codex) else {
            fputs("No quota response from the local Codex app-server.\n", stderr); exit(1)
        }
        print("Codex returned \(quotas.count) quota windows.")
    case let origin where origin.hasPrefix("chrome-extension://"):
        if let url = URL(string: origin), url.scheme == "chrome-extension",
           let id = Bundle.main.object(forInfoDictionaryKey: "CrowPanelExtensionID") as? String, url.host == id { runChromeHost() }
    default: fputs("Unknown CrowPanel companion command.\n", stderr); exit(2)
    }
    exit(0)
}

struct DeviceSetting {
    let id: String
    let label: String
    let low: Int
    let high: Int
    let choices: [String]?
    init(_ id: String, _ label: String, _ low: Int, _ high: Int, _ choices: [String]? = nil) {
        self.id = id; self.label = label; self.low = low; self.high = high; self.choices = choices
    }
}
let deviceSettings = [
    DeviceSetting("north", "North angle", 0, 359), DeviceSetting("pointer", "Pointer speed (%)", 50, 250),
    DeviceSetting("scroll", "Scroll speed", 1, 4), DeviceSetting("reverse", "Reverse scroll", 0, 1, ["Off", "On"]),
    DeviceSetting("bright", "Brightness (8-255)", 8, 255), DeviceSetting("dark", "Dark Trackpad", 0, 1, ["Off", "On"]),
    DeviceSetting("macbutton", "Mac knob press", 0, 2, ["Off", "Switch scroll / AeroSpace", "Play / pause"]),
    DeviceSetting("questkeys", "Quest command style", 0, 1, ["Media commands", "YouTube keyboard shortcuts"]),
    DeviceSetting("carplay", "Honda play / pause", 0, 1, ["Off", "Verified on vehicle"]),
    DeviceSetting("carprev", "Honda previous track", 0, 1, ["Off", "Verified on vehicle"]),
    DeviceSetting("carnext", "Honda next track", 0, 1, ["Off", "Verified on vehicle"]),
    DeviceSetting("carup", "Honda volume up", 0, 1, ["Off", "Verified on vehicle"]),
    DeviceSetting("cardown", "Honda volume down", 0, 1, ["Off", "Verified on vehicle"]),
    DeviceSetting("rimscroll", "Rim slide scroll", 0, 1, ["Off", "On"]),
    DeviceSetting("rightclick", "Hold for right click (ms, 0 = off)", 0, 1500),
    DeviceSetting("finegain", "Fine pointer speed (%)", 10, 100),
    DeviceSetting("hondakeys", "Honda key style", 0, 1, ["Consumer media keys", "Keyboard media keys"])
]

func printable(_ text: String, limit: Int) -> String {
    String(text.unicodeScalars.filter { (32...126).contains($0.value) }.prefix(limit))
}

final class Companion: NSObject, NSApplicationDelegate, NSMenuDelegate {
    private let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
    private let menu = NSMenu()
    private let serial = SerialPort()
    private let bluetooth = BluetoothPort()
    private var ticker: Timer?
    private var route = ""
    private var ready = false
    private var settings: [String: Int] = [:]
    private var codex: [Quota] = []
    private var lastQuota: [Quota] = []
    private var sentAlerts = UserDefaults.standard.dictionary(forKey: "sentQuotaAlerts") as? [String: Int] ?? [:]
    private var lastUSBProbe = Date.distantPast, lastHello = Date.distantPast, lastState = Date.distantPast
    private var lastSync = Date.distantPast, lastCodex = Date.distantPast, lastReply = Date.distantPast
    private var codexFetching = false, aeroActive = false, workspaceBusy = false
    private var workspaceSteps: [String] = []
    private var bluetoothWanted: Bool { UserDefaults.standard.bool(forKey: "bluetoothWanted") }
    private var manualPort: String? { UserDefaults.standard.string(forKey: "manualSerial") }
    private var quotaPollActive: Bool { UserDefaults.standard.object(forKey: "readCodexQuotas") as? Bool ?? true }

    func applicationDidFinishLaunching(_ notification: Notification) {
        item.button?.title = "Thumb"
        item.menu = menu
        menu.delegate = self
        bluetooth.onMessage = { [weak self] fields in
            guard let self, self.route == "Bluetooth" else { return }; self.receive(fields)
        }
        ticker = Timer.scheduledTimer(withTimeInterval: 0.08, repeats: true) { [weak self] _ in self?.tick() }
        RunLoop.main.add(ticker!, forMode: .common)
        tick()
    }

    private func updateRoute(_ next: String) {
        guard route != next else { return }
        route = next; ready = false; settings = [:]; lastHello = .distantPast
        lastReply = .distantPast; lastState = .distantPast; lastSync = .distantPast
        workspaceSteps.removeAll()
    }

    private func transmit(_ fields: String...) { _ = queue(wire(fields)) }
    private func queue(_ data: Data) -> Bool {
        if route == "USB" { return serial.send(data) }
        if route == "Bluetooth" { return bluetooth.send(data) }
        return false
    }

    private func tick() {
        let now = Date()
        if now.timeIntervalSince(lastUSBProbe) > 1.3 {
            lastUSBProbe = now
            if !serial.connected, let path = manualPort ?? usbPaths().first { _ = serial.start(path) }
            aeroActive = !NSRunningApplication.runningApplications(withBundleIdentifier: "bobko.aerospace").isEmpty
                && findExecutable("aerospace") != nil
        }
        let usbMessages = serial.tick()
        let useUSB = serial.connected
        bluetooth.enable(bluetoothWanted && !useUSB)
        bluetooth.maintain()
        updateRoute(useUSB ? "USB" : bluetooth.ready ? "Bluetooth" : "")
        if useUSB { for fields in usbMessages { receive(fields) } }
        if !route.isEmpty {
            if ready && now.timeIntervalSince(lastReply) > 5 { ready = false; lastHello = .distantPast }
            if !ready && now.timeIntervalSince(lastHello) > 1.6 { transmit("HELLO"); lastHello = now }
            if ready && now.timeIntervalSince(lastState) > 1.8 {
                let playback = store.read(Playback.self, name: "YouTubeMusic.json")
                let playing = playback.map { $0.playing && (0...22).contains(epoch - $0.observed) } ?? false
                transmit("STATE", String(epoch), aeroActive ? "1" : "0", playing ? "1" : "0")
                lastState = now
            }
            if ready && now.timeIntervalSince(lastSync) > 4 { syncQuotas(); lastSync = now }
        }
        if quotaPollActive && now.timeIntervalSince(lastCodex) > 180 { fetchCodex() }
        item.button?.toolTip = ready ? "CrowPanel connected by \(route)" : "CrowPanel settings and quotas"
    }

    private func receive(_ fields: [String]) {
        guard let op = fields.first else { return }
        lastReply = Date()
        switch op {
        case "READY": ready = true; lastQuota = []; lastSync = .distantPast; lastState = .distantPast
        case "CFG":
            if fields.count == 3, let value = Int(fields[2]), deviceSettings.contains(where: { $0.id == fields[1] && ($0.low...$0.high).contains(value) }) { settings[fields[1]] = value }
        case "WORKSPACE":
            if ready && fields.count == 2 && ["next", "prev"].contains(fields[1]) { stepWorkspace(fields[1]) }
        default: break
        }
    }

    private func quotas() -> [Quota] {
        let stamp = epoch
        return providerNames.flatMap { name -> [Quota] in
            let values = name == "Codex" ? codex : store.read([Quota].self, name: "\(name).json") ?? []
            return values.isEmpty ? [Quota(provider: name, id: "missing", label: "No current reading",
                                           percent: nil, resetsAt: nil, observed: 0)] : values.map { q in
                var q = q
                if let reset = q.resetsAt, reset <= stamp { q.percent = nil; q.amount = nil }
                return q
            }
        }
    }

    private func syncQuotas() {
        let values = quotas()
        let stamp = epoch
        let visible = Array(values.prefix(48))
        let keys = visible.compactMap { $0.alertKey(now: stamp) }.filter { sentAlerts[$0] == nil }
        if visible != lastQuota || !keys.isEmpty {
            var data = wire(["QBEGIN"])
            for (index, q) in visible.enumerated() {
                let amount = q.amount.map(String.init) ?? "-"
                data.append(wire(["Q", String(index), q.provider, printable(q.label, limit: 38),
                                  String(q.remaining(now: stamp) ?? -1), String(q.resetsAt ?? 0), String(q.observed), amount]))
            }
            data.append(wire(["QEND"]))
            if !keys.isEmpty { data.append(wire(["ALERT"])) }
            if queue(data) {
                lastQuota = visible
                sentAlerts = sentAlerts.filter { stamp - $0.value < 8 * 86400 }
                for key in keys { sentAlerts[key] = stamp }
                UserDefaults.standard.set(sentAlerts, forKey: "sentQuotaAlerts")
            }
        }
    }

    private func fetchCodex() {
        guard !codexFetching else { return }
        lastCodex = Date()
        guard let executable = findExecutable("codex") else { return }
        codexFetching = true
        DispatchQueue.global(qos: .utility).async { [weak self] in
            let result = codexQuota(executable)
            DispatchQueue.main.async { [weak self] in
                if let result, self?.quotaPollActive == true { self?.codex = result }
                self?.codexFetching = false
            }
        }
    }

    private func stepWorkspace(_ direction: String) {
        guard aeroActive else { transmit("AERO_OFF"); return }
        if workspaceSteps.count < 8 { workspaceSteps.append(direction) }
        runNextWorkspace()
    }

    private func runNextWorkspace() {
        guard ready, !workspaceBusy, !workspaceSteps.isEmpty, let executable = findExecutable("aerospace") else { return }
        let direction = workspaceSteps.removeFirst()
        workspaceBusy = true
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let discover = Process(), step = Process(), workspaces = Pipe()
            for command in [discover, step] {
                command.executableURL = URL(fileURLWithPath: executable)
                command.standardError = FileHandle.nullDevice
            }
            discover.arguments = ["list-workspaces", "--monitor", "focused", "--empty", "no"]
            discover.standardOutput = workspaces
            step.arguments = ["workspace", "--stdin", "--wrap-around", direction]
            step.standardInput = workspaces
            step.standardOutput = FileHandle.nullDevice
            let succeeded: Bool
            do {
                try discover.run(); try step.run(); step.waitUntilExit(); discover.waitUntilExit()
                succeeded = step.terminationStatus == 0 && discover.terminationStatus == 0
            } catch {
                if discover.isRunning { discover.terminate() }
                succeeded = false
            }
            DispatchQueue.main.async { [weak self] in
                guard let self else { return }
                self.workspaceBusy = false
                if succeeded { self.runNextWorkspace() }
                else { self.workspaceSteps.removeAll(); self.transmit("AERO_OFF") }
            }
        }
    }

    private func add(_ title: String, _ action: Selector? = nil, state: Bool? = nil) -> NSMenuItem {
        let row = NSMenuItem(title: title, action: action, keyEquivalent: "")
        row.target = self
        if let state { row.state = state ? .on : .off }
        return row
    }

    func menuNeedsUpdate(_ menu: NSMenu) {
        menu.removeAllItems()
        menu.addItem(add(ready ? "Connected over \(route)" : route.isEmpty ? "Panel offline" : "Connecting over \(route)…"))
        menu.addItem(add("Use Bluetooth when unplugged", #selector(toggleBluetooth), state: bluetoothWanted))
        if bluetoothWanted && route.isEmpty { menu.addItem(add(bluetooth.status)) }
        menu.addItem(add("Select USB port…", #selector(selectSerial)))
        menu.addItem(.separator())
        let listed = add("Panel settings")
        let sub = NSMenu()
        for spec in deviceSettings {
            let current = settings[spec.id]
            let caption = current.map { spec.choices?[$0] ?? String($0) } ?? "—"
            let entry = add("\(spec.label) · \(caption)", ready ? #selector(editSetting(_:)) : nil)
            entry.representedObject = spec.id
            sub.addItem(entry)
        }
        listed.submenu = sub; menu.addItem(listed)
        let root = add("AI usage quotas")
        let usage = NSMenu()
        let stamp = epoch
        for q in quotas() {
            let amount = q.percent.map { "\($0)% left" } ?? q.amount.map { "\($0) left" } ?? "Unavailable"
            var status = "\(q.provider) · \(q.label) · \(amount)"
            if let reset = q.resetsAt, reset > stamp {
                status += " · resets \(Date(timeIntervalSince1970: Double(reset)).formatted(date: .abbreviated, time: .shortened))"
            }
            if q.observed > 0 { status += " · seen \(max(0, stamp - q.observed) / 60)m ago" }
            usage.addItem(add(status))
        }
        root.submenu = usage; menu.addItem(root)
        menu.addItem(add("Read Codex quotas", #selector(toggleCodex), state: quotaPollActive))
        if quotaPollActive { menu.addItem(add("Refresh Codex now", #selector(refreshCodex))) }
        menu.addItem(.separator())
        menu.addItem(add("Register YouTube Music with Chrome…", #selector(registerChrome)))
        menu.addItem(add("Set Wi-Fi for updates…", ready ? #selector(setWifi) : nil))
        menu.addItem(add("Quit", #selector(quit)))
    }

    @objc private func toggleBluetooth() { UserDefaults.standard.set(!bluetoothWanted, forKey: "bluetoothWanted"); tick() }
    @objc private func toggleCodex() {
        UserDefaults.standard.set(!quotaPollActive, forKey: "readCodexQuotas")
        if quotaPollActive { fetchCodex() } else { codex = [] }
    }
    @objc private func refreshCodex() { if quotaPollActive { fetchCodex() } }
    @objc private func registerChrome() {
        guard let binary = Bundle.main.executableURL,
              let id = Bundle.main.object(forInfoDictionaryKey: "CrowPanelExtensionID") as? String else { return }
        let sheet = alert("Register YouTube Music", "Connect the CrowPanel Chrome extension to this copy of the companion. Register again if you move the app.")
        sheet.addButton(withTitle: "Register"); sheet.addButton(withTitle: "Cancel")
        guard sheet.runModal() == .alertFirstButtonReturn else { return }
        let host = FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/Application Support/Google/Chrome/NativeMessagingHosts", isDirectory: true)
        do {
            try FileManager.default.createDirectory(at: host, withIntermediateDirectories: true)
            let manifest: [String: Any] = ["name": "com.crowpanel.thumb", "description": "CrowPanel Thumb playback state",
                                           "path": binary.path, "type": "stdio", "allowed_origins": ["chrome-extension://\(id)/"]]
            let data = try JSONSerialization.data(withJSONObject: manifest, options: [.prettyPrinted, .sortedKeys])
            try data.write(to: host.appendingPathComponent("com.crowpanel.thumb.json"), options: .atomic)
            alert("Chrome host registered", "Load the included chrome folder unpacked in Chrome and reload YouTube Music.").runModal()
        } catch {
            alert("Registration failed", error.localizedDescription).runModal()
        }
    }
    @objc private func quit() { NSApp.terminate(nil) }

    // The dial joins this network only while checking for updates or serving Web settings.
    @objc private func setWifi() {
        guard ready else { return }
        let prompt = alert("Wi-Fi for updates", "The panel joins this network only while you check for updates or open Web settings. Names and passwords must be plain ASCII; use Wi-Fi setup on the panel for anything else.")
        let stack = NSStackView(frame: NSRect(x: 0, y: 0, width: 285, height: 56))
        stack.orientation = .vertical
        let ssid = NSTextField(frame: NSRect(x: 0, y: 0, width: 285, height: 24))
        ssid.placeholderString = "Network name"
        let password = NSSecureTextField(frame: NSRect(x: 0, y: 0, width: 285, height: 24))
        password.placeholderString = "Password"
        stack.addArrangedSubview(ssid); stack.addArrangedSubview(password)
        prompt.accessoryView = stack; prompt.addButton(withTitle: "Save"); prompt.addButton(withTitle: "Cancel")
        guard prompt.runModal() == .alertFirstButtonReturn, ready else { return }
        let name = ssid.stringValue, secret = password.stringValue
        let plain = { (text: String) in text.unicodeScalars.allSatisfy { (32...126).contains($0.value) } }
        guard (1...32).contains(name.count), secret.count <= 63, plain(name), plain(secret) else {
            alert("Wi-Fi not sent", "Use a 1–32 character ASCII name and a password up to 63 ASCII characters, or run Wi-Fi setup on the panel.").runModal(); return
        }
        transmit("WIFI", name, secret)
    }

    private func alert(_ title: String, _ message: String) -> NSAlert {
        let sheet = NSAlert(); sheet.messageText = title; sheet.informativeText = message
        NSApp.activate(ignoringOtherApps: true)
        return sheet
    }

    @objc private func selectSerial() {
        let prompt = alert("USB port", "Leave blank for automatic detection. Choose only the CrowPanel’s /dev/cu.usbmodem port.")
        let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 285, height: 24))
        field.stringValue = manualPort ?? ""
        prompt.accessoryView = field; prompt.addButton(withTitle: "Save"); prompt.addButton(withTitle: "Cancel")
        guard prompt.runModal() == .alertFirstButtonReturn else { return }
        let name = field.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
        guard name.isEmpty || (name.hasPrefix("/dev/cu.usbmodem") && FileManager.default.fileExists(atPath: name)) else {
            alert("USB port unavailable", "Enter an existing CrowPanel USB serial port.").runModal(); return
        }
        UserDefaults.standard.set(name.isEmpty ? nil : name, forKey: "manualSerial")
        serial.stop(); updateRoute(""); lastUSBProbe = .distantPast; tick()
    }

    @objc private func editSetting(_ item: NSMenuItem) {
        guard ready, let id = item.representedObject as? String,
              let spec = deviceSettings.first(where: { $0.id == id }), let value = settings[id] else { return }
        let prompt = alert(spec.label, spec.choices == nil ? "Enter a value from \(spec.low) to \(spec.high)." : "Select a value to save on the CrowPanel.")
        let suggested: () -> Int?
        if let choices = spec.choices {
            let popup = NSPopUpButton(frame: NSRect(x: 0, y: 0, width: 260, height: 26))
            popup.addItems(withTitles: choices); popup.selectItem(at: value)
            prompt.accessoryView = popup; suggested = { popup.indexOfSelectedItem }
        } else {
            let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 125, height: 23))
            field.stringValue = String(value)
            prompt.accessoryView = field; suggested = { Int(field.stringValue) }
        }
        prompt.addButton(withTitle: "Save"); prompt.addButton(withTitle: "Cancel")
        guard prompt.runModal() == .alertFirstButtonReturn, ready else { return }
        guard let next = suggested(), (spec.low...spec.high).contains(next) else {
            alert("Value out of range", "Choose a value from \(spec.low) to \(spec.high).").runModal(); return
        }
        transmit("SET", id, String(next))
    }
}

let app = NSApplication.shared
let companion = Companion()
app.delegate = companion
app.setActivationPolicy(.accessory)
app.run()
