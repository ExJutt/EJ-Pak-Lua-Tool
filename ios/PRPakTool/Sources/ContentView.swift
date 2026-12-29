import SwiftUI
import UniformTypeIdentifiers

struct ContentView: View {
    @State private var pakPath: String = ""
    @State private var overridePath: String = ""
    @State private var luaPath: String = ""
    @State private var log: String = "Ready."
    @State private var tab = 0

    let accent = Color(red: 0.0, green: 0.9, blue: 0.63)

    var body: some View {
        ZStack {
            Color(red: 0.05, green: 0.07, blue: 0.09).ignoresSafeArea()
            VStack(spacing: 12) {
                Text(PRPakBridge.versionString())
                    .font(.system(size: 18, weight: .bold, design: .monospaced))
                    .foregroundColor(accent)
                    .padding(.top, 8)

                Picker("", selection: $tab) {
                    Text("PAK").tag(0)
                    Text("Lua").tag(1)
                    Text("Tools").tag(2)
                }
                .pickerStyle(.segmented)
                .padding(.horizontal)

                if tab == 0 { pakTab }
                if tab == 1 { luaTab }
                if tab == 2 { toolsTab }

                Spacer()
            }
        }
    }

    var pakTab: some View {
        VStack(spacing: 10) {
            TextField("PAK path", text: $pakPath)
                .textFieldStyle(.roundedBorder)
            TextField("Override dir", text: $overridePath)
                .textFieldStyle(.roundedBorder)

            HStack {
                Button("Unpack") {
                    log = PRPakBridge.unpackPak(pakPath, output: NSHomeDirectory() + "/Documents/out")
                }
                Button("Repack") {
                    log = PRPakBridge.repackPak(pakPath, override: overridePath, output: NSHomeDirectory() + "/Documents/repacked.pak")
                }
            }
            .buttonStyle(.borderedProminent)
            .tint(accent)
        }
        .padding()
    }

    var luaTab: some View {
        VStack(spacing: 10) {
            TextField("Lua / Luac path", text: $luaPath)
                .textFieldStyle(.roundedBorder)
            HStack {
                Button("Compile") {
                    log = PRPakBridge.compileLua(luaPath, out: NSHomeDirectory() + "/Documents/out.luac")
                }
                Button("Decompile") {
                    log = PRPakBridge.decompileLua(luaPath, out: NSHomeDirectory() + "/Documents/out.lua")
                }
            }
            .buttonStyle(.borderedProminent)
            .tint(accent)
        }
        .padding()
    }

    var toolsTab: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Developed By: Ex_Jutt").foregroundColor(.gray)
            Text("Supports: Unpack / Repack / Lua Edit / Compile / Decompile")
                .font(.caption).foregroundColor(.gray)
            ScrollView {
                Text(log)
                    .font(.system(size: 12, design: .monospaced))
                    .foregroundColor(.green)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
            .frame(height: 180)
            .background(Color.black.opacity(0.5))
            .cornerRadius(8)
        }
        .padding()
    }
}
