// Optional, separately signed system bridge. The app supplies one bounded
// request on stdin. No account data, tool definitions or saved keys enter it.
import Foundation
#if canImport(FoundationModels)
import FoundationModels

@available(macOS 26.0, *)
@Generable
private struct TextAnswer {
    @Guide(description: "The complete plain text response without a heading, JSON wrapper or Markdown.")
    var answer: String
}

@available(macOS 26.0, *)
@Generable
private struct WritePreview {
    var action: String
    var source: String
    var to: String
    var subject: String
    var body: String
    var date: String
    var time: String
    var minutes: String
    var value: String
}

@available(macOS 26.0, *)
@Generable
private struct MailNote {
    @Guide(.anyOf(["priority", "personal", "reply", "receipt", "notification", "subscription", "spam"]))
    var category: String

    @Guide(description: "One or two clear sentences in the language specified by the system instructions. Explain what changed and any specific action or deadline. Omit setup details, code, and footer text.")
    var summary: String
}
#endif

@main
private enum BoltmailIntelligence {
    private static func write(_ value: [String: String]) {
        guard let data = try? JSONSerialization.data(withJSONObject: value) else { return }
        FileHandle.standardOutput.write(data)
    }

    static func main() async {
        #if canImport(FoundationModels)
        if #available(macOS 26.0, *) {
            switch SystemLanguageModel.default.availability {
            case .available: break
            case .unavailable(.deviceNotEligible): return write(["status": "ineligible"])
            case .unavailable(.appleIntelligenceNotEnabled): return write(["status": "disabled"])
            case .unavailable(.modelNotReady): return write(["status": "downloading"])
            case .unavailable: return write(["status": "unavailable"])
            @unknown default: return write(["status": "unavailable"])
            }
            if CommandLine.arguments.dropFirst().first == "--probe" {
                return write(["status": "ready"])
            }
            do {
                var input = Data()
                while input.count <= 16384,
                      let chunk = try FileHandle.standardInput.read(upToCount: 16385 - input.count),
                      !chunk.isEmpty { input.append(chunk) }
                guard input.count <= 16384,
                      let request = try JSONSerialization.jsonObject(with: input) as? [String: String],
                      let instruction = request["instructions"], let message = request["message"] else {
                    return write(["status": "invalid"])
                }
                let session = LanguageModelSession(instructions: instruction)
                if request["format"] == "preview" {
                    let response = try await session.respond(to: message, generating: WritePreview.self)
                    let p = response.content
                    return write(["action": p.action, "source": p.source, "to": p.to, "subject": p.subject,
                                  "body": p.body, "date": p.date, "time": p.time, "minutes": p.minutes, "value": p.value])
                }
                if request["format"] == "answer" {
                    let response = try await session.respond(to: message, generating: TextAnswer.self)
                    return write(["answer": response.content.answer])
                }
                let reply = try await session.respond(to: message, generating: MailNote.self)
                write(["category": reply.content.category, "summary": reply.content.summary])
            } catch {
                // Refusals, context limits and unsupported languages fall
                // back to the app's local classifier. Never log the prompt.
                write(["status": "declined"])
            }
            return
        }
        #endif
        write(["status": "unsupported"])
    }
}
