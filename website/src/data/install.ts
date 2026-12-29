/** Build-from-source lines matching README.md until prebuilt Orlok releases are published. */
export const installs = [
  {
    id: "mac",
    name: "macOS",
    where: "In Terminal, on Apple silicon with macOS 15+ and Xcode Command Line Tools",
    line: "git clone https://github.com/thehaseebahmed/orlok && cd orlok && ./scripts/bootstrap.sh && ./scripts/build.sh",
  },
  {
    id: "windows",
    name: "Windows",
    where: "In Git Bash, on Windows 11 x64 with LLVM, MSVC Build Tools and Windows SDK",
    line: "git clone https://github.com/thehaseebahmed/orlok && cd orlok && ./scripts/install-toolchain.sh windows-x86_64 && ./scripts/build-windows.sh",
  },
  {
    id: "linux",
    name: "Linux",
    where: "In a terminal, on Linux x64 with Clang and wgpu-native",
    line: "git clone https://github.com/thehaseebahmed/orlok && cd orlok && ./scripts/install-toolchain.sh linux-x86_64 && ./scripts/build-linux.sh",
  },
] as const;
