import AppKit
import AVFoundation
import CoreMedia

// Only reply on the IPC channel. No files, network requests or audio diagnostics.
private func reply(_ message: String) {
    do {
        try FileHandle.standardOutput.write(contentsOf: Data((message + "\n").utf8))
    } catch {
        exit(1)  // The controller went away. Never keep recording in the background.
    }
}

private func authorization() -> String {
    switch AVCaptureDevice.authorizationStatus(for: .audio) {
    case .authorized: return "AUTH OK"
    case .notDetermined: return "AUTH UNKNOWN"
    default: return "AUTH DENIED"
    }
}

private func outputIsPipe() -> Bool {
    var info = stat()
    guard fstat(STDOUT_FILENO, &info) == 0 else { return false }
    let kind = info.st_mode & S_IFMT
    return kind == S_IFIFO || kind == S_IFSOCK
}

// One instance per utterance. AVFoundation resamples to signed little-endian PCM.
private final class Clip: NSObject, AVCaptureAudioDataOutputSampleBufferDelegate {
    private let session = AVCaptureSession()
    private let output = AVCaptureAudioDataOutput()
    private let samples = DispatchQueue(label: "local.lastpager.samples")
    private var audio = Data()
    private var failed = false
    private let limit = 12 * 16_000 * 2

    func begin() -> Bool {
        guard let device = AVCaptureDevice.default(for: .audio),
              let input = try? AVCaptureDeviceInput(device: device),
              session.canAddInput(input) else { return false }
        session.addInput(input)
        output.audioSettings = [
            AVFormatIDKey: kAudioFormatLinearPCM,
            AVSampleRateKey: 16_000,
            AVNumberOfChannelsKey: 1,
            AVLinearPCMBitDepthKey: 16,
            AVLinearPCMIsFloatKey: false,
            AVLinearPCMIsBigEndianKey: false,
            AVLinearPCMIsNonInterleaved: false
        ]
        guard session.canAddOutput(output) else { return false }
        output.setSampleBufferDelegate(self, queue: samples)
        session.addOutput(output)
        session.startRunning()
        return session.isRunning
    }

    func captureOutput(_ output: AVCaptureOutput, didOutput sample: CMSampleBuffer,
                       from connection: AVCaptureConnection) {
        guard !failed, audio.count < limit else { return }
        guard let description = CMSampleBufferGetFormatDescription(sample),
              let format = CMAudioFormatDescriptionGetStreamBasicDescription(description)?.pointee,
              format.mFormatID == kAudioFormatLinearPCM, format.mSampleRate == 16_000,
              format.mChannelsPerFrame == 1, format.mBitsPerChannel == 16,
              format.mFormatFlags & kAudioFormatFlagIsSignedInteger != 0,
              format.mFormatFlags & (kAudioFormatFlagIsFloat | kAudioFormatFlagIsBigEndian) == 0,
              let block = CMSampleBufferGetDataBuffer(sample) else { failed = true; return }
        let count = min(CMBlockBufferGetDataLength(block), limit - audio.count)
        guard count > 0, count % 2 == 0 else { failed = true; return }
        var chunk = Data(count: count)
        let status = chunk.withUnsafeMutableBytes { raw in
            CMBlockBufferCopyDataBytes(block, atOffset: 0, dataLength: count,
                                       destination: raw.baseAddress!)
        }
        if status == noErr { audio.append(chunk) } else { failed = true }
    }

    func end(keep: Bool) -> String? {
        output.setSampleBufferDelegate(nil, queue: nil)
        if session.isRunning { session.stopRunning() }
        return samples.sync {
            defer {
                audio.resetBytes(in: 0..<audio.count)
                audio.removeAll(keepingCapacity: false)
            }
            guard keep, !failed, !audio.isEmpty else { return nil }
            return audio.base64EncodedString()
        }
    }
}

// All control operations are serialized off the main run loop so TCC remains responsive.
private final class Controller {
    let control = DispatchQueue(label: "local.lastpager.control")
    private var active: Clip?
    private var asking = false
    private var deadline = DispatchTime.now()

    func handle(_ command: String?) {
        switch command {
        case "CHECK":
            reply(authorization())
        case "AUTH":
            let status = authorization()
            guard status == "AUTH UNKNOWN" else { reply(status); return }
            guard !asking else { reply("ERROR"); return }
            asking = true
            DispatchQueue.main.async {
                AVCaptureDevice.requestAccess(for: .audio) { granted in
                    self.control.async {
                        self.asking = false
                        reply(granted ? "AUTH OK" : "AUTH DENIED")
                    }
                }
            }
        case "START":
            guard active == nil, !asking, outputIsPipe(), authorization() == "AUTH OK" else {
                reply("ERROR"); return
            }
            let clip = Clip()
            deadline = .now() + .seconds(12)
            guard clip.begin(), DispatchTime.now() < deadline else {
                _ = clip.end(keep: false)
                reply("ERROR"); return
            }
            active = clip
            control.asyncAfter(deadline: deadline) { [weak clip] in
                guard let clip = clip, self.active === clip else { return }
                self.active = nil
                _ = clip.end(keep: false)
                reply("ERROR")
            }
            reply("REC")
        case "STOP":
            guard let clip = active else { reply("ERROR"); return }
            active = nil
            if let pcm = clip.end(keep: DispatchTime.now() < deadline) {
                reply("PCM " + pcm)
            } else {
                reply("ERROR")
            }
        case "CANCEL", nil:
            _ = active?.end(keep: false)
            active = nil
            if command == nil { exit(0) }
            reply("CANCELLED")
        default:
            reply("ERROR")
        }
    }
}

private let controller = Controller()
private let app = NSApplication.shared
app.setActivationPolicy(.accessory)
DispatchQueue.main.async {
    reply("READY")
    DispatchQueue.global(qos: .userInitiated).async {
        while let command = readLine() {
            controller.control.async { controller.handle(command) }
        }
        controller.control.async { controller.handle(nil) }
    }
}
app.run()
