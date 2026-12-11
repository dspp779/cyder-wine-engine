import CoreGraphics
let list = CGWindowListCopyWindowInfo([.optionAll], kCGNullWindowID) as! [[String: Any]]
for w in list {
    let owner = w[kCGWindowOwnerName as String] as? String ?? ""
    let name = w[kCGWindowName as String] as? String ?? ""
    let b = w[kCGWindowBounds as String] as? [String: Any] ?? [:]
    if owner.lowercased().contains("wine") || owner.lowercased().contains("gl-gdi") || name.contains("gl-gdi") {
        print(w[kCGWindowNumber as String]!, owner, name, b["Width"] ?? 0, b["Height"] ?? 0)
    }
}
