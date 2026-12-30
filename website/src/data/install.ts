/**
 * What each system downloads. `files` are the ends of the names in .github/workflows/release.yml, the main one
 * first. tests/site.spec.ts checks them.
 */
export const installs = [
  {
    id: "mac",
    name: "macOS",
    files: ["macos-arm64.dmg", "macos-arm64.zip"],
    needs: "macOS 15 or newer on Apple silicon.",
    first: "macOS blocks the first start. Allow it in System Settings › Privacy & Security with Open Anyway.",
  },
  {
    id: "windows",
    name: "Windows",
    files: ["windows-x64-setup.exe", "windows-x64.zip"],
    needs: "Windows 11 on x64.",
    first: "The installer is unsigned, so SmartScreen warns. Choose More info, then Run anyway.",
  },
  {
    id: "linux",
    name: "Linux",
    files: ["linux-x64.AppImage", "linux-x64.deb", "linux-x64.rpm"],
    needs: "Linux on x64 with glibc 2.38 or newer.",
    first: "Make the AppImage executable before you start it.",
  },
] as const;
