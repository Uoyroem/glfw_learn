#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SDK="${ANDROID_SDK_ROOT:-/opt/android-sdk}"
BUILD_DIR="${ROOT}/build-android"
ABI="${ANDROID_ABI:-arm64-v8a}"
PLATFORM=android-26

if [[ ! -x "${SDK}/cmdline-tools/latest/bin/sdkmanager" ]]; then
  mkdir -p "${SDK}/cmdline-tools"
  tmp="$(mktemp -d)"
  wget -q -O "${tmp}/cmdtools.zip" \
    https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
  unzip -q "${tmp}/cmdtools.zip" -d "${tmp}"
  rm -rf "${SDK}/cmdline-tools/latest"
  mv "${tmp}/cmdline-tools" "${SDK}/cmdline-tools/latest"
  rm -rf "${tmp}"
fi

if [[ ! -d "${SDK}/platforms/android-34" || ! -d "${SDK}/ndk" || ! -x "${SDK}/build-tools/34.0.0/aapt2" ]]; then
  yes | "${SDK}/cmdline-tools/latest/bin/sdkmanager" --sdk_root="${SDK}" --licenses \
    >/dev/null || true
  "${SDK}/cmdline-tools/latest/bin/sdkmanager" --sdk_root="${SDK}" \
    "platforms;android-34" "build-tools;34.0.0" "ndk;26.3.11579264"
fi

NDK="$(echo "${SDK}"/ndk/* | awk '{print $1}')"
if [[ ! -f "${NDK}/build/cmake/android.toolchain.cmake" ]]; then
  echo "Android NDK toolchain was not installed" >&2
  exit 1
fi

cmake -S "${ROOT}" -B "${BUILD_DIR}" \
  -DCMAKE_TOOLCHAIN_FILE="${NDK}/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="${ABI}" \
  -DANDROID_PLATFORM="${PLATFORM}" \
  -DANDROID_STL=c++_static \
  -DANDROID_CPP_FEATURES=exceptions \
  -DCMAKE_BUILD_TYPE=Release
cmake --build "${BUILD_DIR}" --parallel

TOOLS="${SDK}/build-tools/34.0.0"
STAGE="$(mktemp -d)"
trap 'rm -rf "${STAGE}"' EXIT

"${TOOLS}/aapt2" link \
  -o "${STAGE}/base.apk" \
  --manifest "${ROOT}/android/AndroidManifest.xml" \
  -I "${SDK}/platforms/android-34/android.jar" \
  --min-sdk-version 24 \
  --target-sdk-version 34

SO="$(find "${BUILD_DIR}" -name libglfw_learn.so -print -quit)"
if [[ -z "${SO}" ]]; then
  echo "libglfw_learn.so was not built" >&2
  exit 1
fi
mkdir -p "${STAGE}/lib/${ABI}" "${STAGE}/assets/shaders"
cp "${SO}" "${STAGE}/lib/${ABI}/"
cp "${BUILD_DIR}/apk-assets/shaders/"*.spv "${STAGE}/assets/shaders/"
(
  cd "${STAGE}"
  zip -q -r base.apk "lib/${ABI}/libglfw_learn.so" assets
)

"${TOOLS}/zipalign" -f -p 4 "${STAGE}/base.apk" "${STAGE}/aligned.apk"
KEYSTORE="${BUILD_DIR}/debug.keystore"
if [[ ! -f "${KEYSTORE}" ]]; then
  keytool -genkeypair -keystore "${KEYSTORE}" -storepass android -keypass android \
    -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=glfw_learn Debug,O=glfw_learn,C=US"
fi
"${TOOLS}/apksigner" sign \
  --ks "${KEYSTORE}" --ks-pass pass:android --key-pass pass:android \
  --out "${BUILD_DIR}/glfw_learn.apk" "${STAGE}/aligned.apk"
echo "Wrote ${BUILD_DIR}/glfw_learn.apk"
