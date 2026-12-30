/**
 * What each system downloads, and how it builds Orlok from source.
 * `files` are the ends of the names in .github/workflows/release.yml, the main one first.
 * `line` matches README.md. tests/site.spec.ts checks both.
 */
export const installs = [
  {
    id: "mac",
    name: "macOS",
    files: ["macos-arm64.dmg", "macos-arm64.zip"],
    needs: "macOS 15 or newer on Apple silicon.",
    first: "macOS blocks the first start. Allow it in System Settings › Privacy & Security with Open Anyway.",
    where: "In Terminal, on Apple silicon with macOS 15+ and Xcode Command Line Tools",
    line: "git clone https://github.com/thehaseebahmed/orlok && cd orlok && ./scripts/bootstrap.sh && ./scripts/build.sh",
  },
  {
    id: "windows",
    name: "Windows",
    files: ["windows-x64-setup.exe", "windows-x64.zip"],
    needs: "Windows 11 on x64.",
    first: "The installer is unsigned, so SmartScreen warns. Choose More info, then Run anyway.",
    where: "In Git Bash, on Windows 11 x64 with LLVM, MSVC Build Tools and Windows SDK",
    line: "git clone https://github.com/thehaseebahmed/orlok && cd orlok && ./scripts/install-toolchain.sh windows-x86_64 && ./scripts/build-windows.sh",
  },
  {
    id: "linux",
    name: "Linux",
    files: ["linux-x64.AppImage", "linux-x64.deb", "linux-x64.rpm"],
    needs: "Linux on x64 with glibc 2.38 or newer.",
    first: "Make the AppImage executable before you start it.",
    where: "In a terminal, on Linux x64 with Clang and wgpu-native",
    line: "git clone https://github.com/thehaseebahmed/orlok && cd orlok && ./scripts/install-toolchain.sh linux-x86_64 && ./scripts/build-linux.sh",
  },
] as const;
