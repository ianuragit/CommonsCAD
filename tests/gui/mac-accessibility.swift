import ApplicationServices
import AppKit

// Only run against the test process on a disposable desktop. Never prompt for AX access.
guard AXIsProcessTrusted() else {
    print("::notice::macOS AX client not authorized. Target machine verification remains open.")
    exit(77)
}
let app = AXUIElementCreateApplication(Int32(CommandLine.arguments[1])!)
func attribute(_ item: AXUIElement, _ key: String) -> CFTypeRef? {
    var value: CFTypeRef?
    AXUIElementCopyAttributeValue(item, key as CFString, &value)
    return value
}
func waitFor(_ step: String, _ check: () -> Bool) {
    for _ in 0..<80 {
        if check() { return }
        Thread.sleep(forTimeInterval: 0.075)
    }
    print("Accessibility timeout", step)
    exit(1)
}
let command = "Command or numeric input"
let filter = "Filter entities"
let labels: Set<String> = [command, filter, "Drawing entities", "Exact geometry in millimetres",
    "Operating instructions", "Rectangle", "Submit command input", "Select first result",
    "Copy guide", "Copy properties", "Copy tool state", "Copy error details"]
let aliases = ["Enter": "Submit command input", "Select first": "Select first result"]
var controls = [String: AXUIElement]()
func visit(_ element: AXUIElement, depth: Int) {
    guard depth < 24 && controls.count < labels.count else { return }
    for key in ["AXTitle", "AXDescription", "AXLabel"] {
        guard let text = attribute(element, key) as? String else { continue }
        let name = aliases[text] ?? text
        if labels.contains(name) { controls[name] = element }
    }
    if let children = attribute(element, "AXChildren") as? [AXUIElement] {
        for child in children.prefix(512) { visit(child, depth: depth + 1) }
    }
}
waitFor("window") { attribute(app, "AXWindows") as? [AXUIElement] != nil }
for _ in 0..<20 {
    for window in attribute(app, "AXWindows") as? [AXUIElement] ?? [] { visit(window, depth: 0) }
    if controls.count == labels.count { break }
    Thread.sleep(forTimeInterval: 0.2)
}
guard controls.count == labels.count else {
    print("Missing accessible controls", labels.subtracting(controls.keys))
    exit(1)
}
func press(_ name: String) {
    let button = controls[name]!
    waitFor(name) { attribute(button, "AXEnabled") as? Bool == true }
    guard AXUIElementPerformAction(button, "AXPress" as CFString) == .success else {
        print("Could not press", name)
        exit(1)
    }
}
func setText(_ name: String, _ text: String) {
    let field = controls[name]!
    guard AXUIElementSetAttributeValue(field, "AXValue" as CFString, text as CFString) == .success,
          attribute(field, "AXValue") as? String == text else {
        print("Could not set", name)
        exit(1)
    }
}
func input(_ text: String) {
    setText(command, text)
    press("Submit command input")
    waitFor("submission") { attribute(controls[command]!, "AXValue") as? String == "" }
}
func copyText(_ button: String, _ expected: String) -> String {
    let board = NSPasteboard.general
    let previous = board.changeCount
    press(button)
    var text = ""
    waitFor(button) {
        guard board.changeCount != previous else { return false }
        text = board.string(forType: .string) ?? ""
        return text.contains(expected)
    }
    return text
}
_ = copyText("Copy guide", "cad_session")
press("Rectangle")
_ = copyText("Copy tool state", "Corner x,y")
input("bad")
_ = copyText("Copy error details", "INVALID_ARGUMENT")
input("0,0")
_ = copyText("Copy tool state", "End x,y")
input("@100,50")
setText(filter, "e1")
press("Select first result")
let text = copyText("Copy properties", "rectangle")
guard let shape = try JSONSerialization.jsonObject(with: Data(text.utf8)) as? [String: Any],
      shape["id"] as? String == "e1", shape["min"] as? [Int] == [0, 0],
      shape["max"] as? [Int] == [100, 50] else { exit(1) }
print("AX palette, command, recovery, guide, selection and exact properties passed")
