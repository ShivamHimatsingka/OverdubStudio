// swift-tools-version:5.9
import PackageDescription

let package = Package(
    name: "Overdub",
    platforms: [.macOS(.v14)],
    targets: [
        .executableTarget(name: "Overdub", path: "Sources/Overdub")
    ]
)
