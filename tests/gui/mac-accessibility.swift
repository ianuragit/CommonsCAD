import ApplicationServices
import Foundation

// Never request or change Accessibility permissions from a test.
guard AXIsProcessTrusted() else {
    print("::notice::Additional macOS AX client test requires an authorized accessibility process. Target machine verification remains open.")
    exit(77)
}
let app = AXUIElementCreateApplication(Int32(CommandLine.arguments[1])!)
func attribute(_ item: AXUIElement, _ key: String) -> CFTypeRef? {
    var value: CFTypeRef?
    AXUIElementCopyAttributeValue(item, key as CFString, &value)
    return value
}
var names: Set<String> = ["Command or numeric input", "Drawing entities",
                          "Exact geometry in millimetres", "Operating instructions"]
func visit(_ element: AXUIElement, depth: Int) {
    guard depth < 24 && !names.isEmpty else { return }
    for key in ["AXTitle", "AXDescription", "AXLabel"] {
        guard let name = attribute(element, key) as? String, names.contains(name) else { continue }
        if name == "Command or numeric input" {
            let key = "AXValue" as CFString
            guard AXUIElementSetAttributeValue(element, key, "REC" as CFString) == .success,
                  attribute(element, "AXValue") as? String == "REC" else { exit(1) }
            AXUIElementSetAttributeValue(element, key, "" as CFString)
        }
        print(name)
        names.remove(name)
    }
    if let children = attribute(element, "AXChildren") as? [AXUIElement] {
        for child in children.prefix(512) { visit(child, depth: depth + 1) }
    }
}
for _ in 0..<30 {
    if let windows = attribute(app, "AXWindows") as? [AXUIElement] {
        for window in windows { visit(window, depth: 0) }
    }
    if names.isEmpty { exit(0) }
    Thread.sleep(forTimeInterval: 0.2)
}
print("Missing accessible controls", names)
exit(1)
