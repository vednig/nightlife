import NightlifeKit
import SwiftUI

@main
struct NightWordMobileApp: App {
    @StateObject private var model = MobileDocument()
    @Environment(\.scenePhase) private var phase

    var body: some Scene {
        WindowGroup {
            RootView(model: model)
                .onOpenURL { model.requestOpen($0) }
        }
        .onChange(of: phase) { _, phase in
            if phase == .background { model.keepDraft() }
        }
    }
}

@MainActor
enum Engine {
    static let core = Result { try Core() }
    static let registry: CommandRegistry? = try? core.get().commands()

    #if NL_FAKE_CORE
    static let isTestDouble = true
    #else
    static let isTestDouble = false
    #endif
}
