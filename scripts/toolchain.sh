# Keep the compiler beside the sealed standard library from the same release.
BLOOD_TAG="0.0.26"
BLOOD_COMMIT="5e39bf1df33b6f948a10ad29dc8060682bf0233d"
BLOOD_MACOS_TAR_SHA256="d057a989731a975d68da322a5cee546b72dff5a0553ae9a7df0bf3cdbe2bf028"
BLOOD_LINUX_TAR_SHA256="48d8559540831112ae35d5699db990eec5176566eee8e3ac29505fd34e62c1e6"
BLOOD_LINUX_ARM64_TAR_SHA256="5dfb7513c951b806aa32caf6c2bfedefd07e509571634624f5f27062ad219870"
BLOOD_WINDOWS_ZIP_SHA256="99ce754484151e748bb0a02d67c5e2889c25ba56f1b1a805a28bc4d96d3f3cbb"
BLOOD_MACOS_SHA256="24396022cdd65d8bbf61c8f4d4e3e091847107a4add767a15f679929cf5aef7b"
BLOOD_LINUX_SHA256="f6f1c44da629d35f7fc79dfb3fe16bbc4ed8aaeaba0877659229b579e2413f40"
BLOOD_LINUX_ARM64_SHA256="8d0df82d3051b200ef1c2b041ec62920c60455dab84893e99ebab2fb51ef47a0"
BLOOD_WINDOWS_SHA256="580804f535ec219689eb722b37f3d7e0c6d2265040b2dc7744290341782568a4"
BLOOD_ENV="${ORLOK_BLOOD:-${SWITCHBLADE_BLOOD:-}}"
if [ -n "$BLOOD_ENV" ]; then
  BLOOD="$BLOOD_ENV"
else
  case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) BLOOD="$ROOT/.toolchain/$BLOOD_TAG/bin/blood.exe" ;;
    *)                    BLOOD="$ROOT/.toolchain/$BLOOD_TAG/blood" ;;
  esac
fi

ensure_std_store() {
  local bdir store
  bdir="$(dirname "$BLOOD")"
  if [ -n "${BLOOD_STD_STORE:-}" ]; then
    store="$BLOOD_STD_STORE"
  elif [ -f "$bdir/std-store/sysroot.k2" ]; then
    store="$bdir/std-store"
  else
    store="$bdir/../share/blood/std-store"
  fi
  if [ ! -f "$store/sysroot.k2" ] || [ ! -d "$store/k2-std" ]; then
    echo "Missing Blood $BLOOD_TAG std-store. Run ./scripts/install-toolchain.sh." >&2
    return 1
  fi
  if [ -e "$ROOT/std/package.blood" ]; then
    echo "An old std/ package would shadow the pinned std-store. Move std/ aside before building." >&2
    return 1
  fi
  export BLOOD_STD_STORE="$store"
}
