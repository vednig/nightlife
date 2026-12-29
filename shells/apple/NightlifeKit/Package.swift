// swift-tools-version: 5.10
import PackageDescription

// The core static library itself is NOT named here: the app targets (project.yml) and
// `scripts/test-kit.sh` pass the search path and `-l` flag, so that one switch chooses
// between the real core and the test double and a release build cannot pick up the latter.
let package = Package(
    name: "NightlifeKit",
    platforms: [.macOS("15.0"), .iOS("17.4")],
    products: [.library(name: "NightlifeKit", targets: ["NightlifeKit"])],
    targets: [
        .systemLibrary(name: "CNightlifeCore"),
        .target(
            name: "NightlifeKit",
            dependencies: ["CNightlifeCore"],
            resources: [.copy("Fonts")]
        ),
        .testTarget(name: "NightlifeKitTests", dependencies: ["NightlifeKit"]),
    ]
)
