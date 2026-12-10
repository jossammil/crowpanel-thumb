import Foundation
import CoreBluetooth
import IOKit
import Darwin

let serviceID = CBUUID(string: "e48dfcc0-e420-4bb3-8b80-193076040000")
let writeID = CBUUID(string: "e48dfcc0-e420-4bb3-8b80-193076040001")
let notifyID = CBUUID(string: "e48dfcc0-e420-4bb3-8b80-193076040002")

struct Lines {
    private var buffer = Data()
    private var discard = false
    mutating func read(_ data: Data) -> [[String]] {
        var messages: [[String]] = []
        for byte in data {
            if byte == 10 {
                if !discard, let line = String(data: buffer, encoding: .ascii) {
                    let fields = line.components(separatedBy: "\t")
                    if fields.count > 1 && fields[0] == "THUMB2" { messages.append(Array(fields.dropFirst())) }
                }
                buffer.removeAll(keepingCapacity: true)
                discard = false
            } else if byte != 13 {
                if buffer.count < 191 { buffer.append(byte) } else { discard = true }
            }
        }
        return messages
    }
}

func wire(_ fields: [String]) -> Data { Data((["THUMB2"] + fields).joined(separator: "\t").appending("\n").utf8) }

func usbPaths() -> [String] {
    guard let matching = IOServiceMatching("IOSerialBSDClient") else { return [] }
    var services: io_iterator_t = 0
    guard IOServiceGetMatchingServices(kIOMainPortDefault, matching, &services) == KERN_SUCCESS else { return [] }
    defer { IOObjectRelease(services) }
    var paths: [String] = []
    while true {
        let service = IOIteratorNext(services)
        if service == 0 { break }
        defer { IOObjectRelease(service) }
        let flags = IOOptionBits(kIORegistryIterateRecursively | kIORegistryIterateParents)
        let product = IORegistryEntrySearchCFProperty(service, kIOServicePlane, "USB Product Name" as CFString,
                                                       kCFAllocatorDefault, flags) as? String
        guard product == "CrowPanel Thumb",
              let path = IORegistryEntryCreateCFProperty(service, "IOCalloutDevice" as CFString,
                                                        kCFAllocatorDefault, 0)?.takeRetainedValue() as? String,
              path.hasPrefix("/dev/cu.usbmodem") else { continue }
        paths.append(path)
    }
    return paths.sorted()
}

final class SerialPort {
    private var fd: Int32 = -1
    private(set) var path: String?
    var connected: Bool { fd >= 0 }
    private var output = Data()
    var reader = Lines()

    func start(_ device: String) -> Bool {
        stop()
        let handle = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK)
        guard handle >= 0 else { return false }
        var options = termios()
        guard tcgetattr(handle, &options) == 0 else { close(handle); return false }
        cfmakeraw(&options)
        _ = cfsetspeed(&options, speed_t(B115200))
        options.c_cflag |= tcflag_t(CLOCAL | CREAD)
        options.c_cflag &= ~tcflag_t(HUPCL)
        guard tcsetattr(handle, TCSANOW, &options) == 0 else { close(handle); return false }
        // Darwin TIOCMBIS: CDC requires DTR and RTS asserted. No 1200-baud bootloader touch.
        var bits: Int32 = Int32(TIOCM_DTR | TIOCM_RTS)
        _ = withUnsafeMutablePointer(to: &bits) { ioctl(handle, 0x8004746c, $0) }
        fd = handle; path = device
        return true
    }

    func stop() {
        if fd >= 0 { close(fd) }
        fd = -1; path = nil; output = Data(); reader = Lines()
    }

    func send(_ data: Data) -> Bool {
        guard connected, output.count + data.count <= 8192 else { return false }
        output.append(data)
        return true
    }

    func tick() -> [[String]] {
        guard connected else { return [] }
        if !output.isEmpty {
            let n = output.withUnsafeBytes { Darwin.write(fd, $0.baseAddress, $0.count) }
            if n > 0 { output.removeFirst(n) }
            else if n < 0 && errno != EAGAIN && errno != EINTR { stop(); return [] }
        }
        var buffer = [UInt8](repeating: 0, count: 2048)
        let n = buffer.withUnsafeMutableBytes { Darwin.read(fd, $0.baseAddress, $0.count) }
        if n > 0 { return reader.read(Data(buffer.prefix(n))) }
        if n < 0 && errno != EAGAIN && errno != EINTR { stop() }
        return []
    }

    deinit { stop() }
}

final class BluetoothPort: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private var central: CBCentralManager?
    private var peripheral: CBPeripheral?
    private var receiver: CBCharacteristic?
    private var sender: CBCharacteristic?
    private var output = Data()
    private var waiting = false
    private var retryAfter = Date.distantPast
    private var connectingSince = Date.distantPast
    private var lineReader = Lines()
    private(set) var ready = false
    private var allowed = false
    var onMessage: (([String]) -> Void)?
    var status: String { central?.state == .unauthorized ? "Bluetooth permission needed" : "Looking for paired CrowPanel" }

    func enable(_ value: Bool) {
        allowed = value
        if allowed && central == nil { central = CBCentralManager(delegate: self, queue: nil) }
        if !allowed {
            central?.stopScan()
            if let peripheral { central?.cancelPeripheralConnection(peripheral) }
            reset()
        }
    }

    func maintain() {
        guard allowed, let central, central.state == .poweredOn else { return }
        if let peripheral {
            if !ready && Date().timeIntervalSince(connectingSince) > 10 {
                central.cancelPeripheralConnection(peripheral)
                reset()
            }
            return
        }
        guard Date() >= retryAfter else { return }
        if let saved = UserDefaults.standard.string(forKey: "crowpanelPeer").flatMap(UUID.init(uuidString:)),
           let known = central.retrievePeripherals(withIdentifiers: [saved]).first, known.state == .connected {
            connect(known)
        } else if let connected = central.retrieveConnectedPeripherals(withServices: [serviceID]).first {
            connect(connected)
        } else if !central.isScanning {
            central.scanForPeripherals(withServices: [serviceID])
        }
    }

    func send(_ data: Data) -> Bool {
        guard ready, output.count + data.count <= 8192 else { return false }
        output.append(data)
        flush()
        return true
    }

    private func connect(_ target: CBPeripheral) {
        guard allowed, peripheral == nil else { return }
        central?.stopScan()
        peripheral = target
        connectingSince = Date()
        central?.connect(target)
    }

    private func reset() {
        peripheral = nil; receiver = nil; sender = nil; ready = false
        waiting = false; output = Data(); lineReader = Lines()
        retryAfter = Date().addingTimeInterval(1.2)
    }

    private func flush() {
        guard ready, !waiting, let peripheral, let sender, !output.isEmpty else { return }
        let size = min(20, output.count)
        waiting = true
        peripheral.writeValue(Data(output.prefix(size)), for: sender, type: .withResponse)
        output.removeFirst(size)
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        if central.state == .poweredOn { maintain() } else { reset() }
    }
    func centralManager(_ central: CBCentralManager, didDiscover target: CBPeripheral, advertisementData: [String: Any], rssi RSSI: NSNumber) {
        connect(target)
    }
    func centralManager(_ central: CBCentralManager, didConnect target: CBPeripheral) {
        guard target == peripheral else { central.cancelPeripheralConnection(target); return }
        target.delegate = self
        target.discoverServices([serviceID])
    }
    func centralManager(_ central: CBCentralManager, didFailToConnect target: CBPeripheral, error: Error?) {
        if target == peripheral { reset() }
    }
    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral target: CBPeripheral, error: Error?) {
        if target == peripheral { reset() }
    }
    func peripheral(_ target: CBPeripheral, didDiscoverServices error: Error?) {
        guard target == peripheral, let service = target.services?.first(where: { $0.uuid == serviceID }) else { return }
        target.discoverCharacteristics([writeID, notifyID], for: service)
    }
    func peripheral(_ target: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard target == peripheral else { return }
        sender = service.characteristics?.first(where: { $0.uuid == writeID })
        receiver = service.characteristics?.first(where: { $0.uuid == notifyID })
        if let receiver { target.setNotifyValue(true, for: receiver) }
    }
    func peripheral(_ target: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?) {
        guard target == peripheral, characteristic == receiver else { return }
        ready = error == nil && characteristic.isNotifying && sender != nil
        if ready { UserDefaults.standard.set(target.identifier.uuidString, forKey: "crowpanelPeer") }
    }
    func peripheral(_ target: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard target == peripheral, characteristic == receiver, let data = characteristic.value, error == nil else { return }
        let messages = lineReader.read(data)
        for message in messages { onMessage?(message) }
    }
    func peripheral(_ target: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        guard target == peripheral, characteristic == sender else { return }
        if error != nil { central?.cancelPeripheralConnection(target); reset(); return }
        waiting = false
        flush()
    }
}
