#!/usr/bin/env bash

# Builds cmavsdk.xcframework, the binary the Swift package links against.
#
# SwiftPM cannot drive CMake, so the C and C++ layers are built separately (see
# .github/workflows/macos.yml) and collected here. Each platform slice gets one
# static library, because MAVSDK is spread across libcmavsdk, libmavsdk and a
# dozen third-party archives, and an XCFramework slice may only name one.
#
# Usage:
#   package_xcframework.bash <build-root> <output-dir>
#
# where <build-root> holds one directory per slice, each containing the .a
# files for that platform:
#
#   <build-root>/ios/*.a
#   <build-root>/ios_simulator_x64/*.a
#   <build-root>/ios_simulator_arm64/*.a
#   <build-root>/macos_x64/*.a
#   <build-root>/macos_arm64/*.a

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "${script_dir}/../.." && pwd)"

build_root="${1:?usage: package_xcframework.bash <build-root> <output-dir>}"
output_dir="${2:?usage: package_xcframework.bash <build-root> <output-dir>}"

work_dir="${output_dir}/xcframework-staging"
xcframework="${output_dir}/cmavsdk.xcframework"

if [ -e "${xcframework}" ]; then
    echo "${xcframework} already exists! Aborting..."
    exit 1
fi

rm -rf "${work_dir}"
mkdir -p "${work_dir}"

# Merges every archive for one platform into a single static library.
merge_slice() {
    local slice=$1
    local slice_dir="${build_root}/${slice}"

    if [ ! -d "${slice_dir}" ]; then
        echo "Missing slice directory: ${slice_dir}"
        exit 1
    fi

    local archives=()
    while IFS= read -r archive; do
        archives+=("${archive}")
    done < <(find "${slice_dir}" -name '*.a' | sort)

    if [ ${#archives[@]} -eq 0 ]; then
        echo "No archives found in ${slice_dir}"
        exit 1
    fi

    echo "Merging ${#archives[@]} archives for ${slice}"
    mkdir -p "${work_dir}/${slice}"
    # -no_warning_for_no_symbols keeps the output readable: several of the
    # third-party archives contain object files with no symbols at all.
    xcrun libtool -static -no_warning_for_no_symbols \
        -o "${work_dir}/${slice}/libcmavsdk.a" "${archives[@]}"
    # The debug symbols are 90% of the size, and everybody has to download it.
    xcrun strip -S "${work_dir}/${slice}/libcmavsdk.a"
}

# Combines two single-architecture libraries into one fat library, which is how
# an XCFramework carries both simulator or both macOS architectures in a slice.
lipo_slices() {
    local output=$1
    shift

    mkdir -p "$(dirname "${output}")"
    echo "Creating fat library $(basename "$(dirname "${output}")")"
    xcrun lipo -create -output "${output}" "$@"
}

for slice in ios ios_simulator_x64 ios_simulator_arm64 macos_x64 macos_arm64; do
    merge_slice "${slice}"
done

lipo_slices "${work_dir}/ios_simulator/libcmavsdk.a" \
    "${work_dir}/ios_simulator_x64/libcmavsdk.a" \
    "${work_dir}/ios_simulator_arm64/libcmavsdk.a"

lipo_slices "${work_dir}/macos/libcmavsdk.a" \
    "${work_dir}/macos_x64/libcmavsdk.a" \
    "${work_dir}/macos_arm64/libcmavsdk.a"

# Every slice exposes the same headers. They are copied rather than referenced
# so the XCFramework stays valid once detached from the repository, and the
# module map is the one the package uses when building against source, so
# `import CMavsdk` means the same thing either way.
headers_dir="${work_dir}/Headers"
mkdir -p "${headers_dir}"
cp -R "${repo_root}/c/src/cmavsdk" "${headers_dir}/cmavsdk"
# The header tree lives alongside the C++ sources that implement it; those have
# no business being shipped.
find "${headers_dir}/cmavsdk" -name '*.cpp' -delete
cp "${repo_root}/swift/Sources/CMavsdk/include/module.modulemap" "${headers_dir}/module.modulemap"

mkdir -p "${output_dir}"
xcrun xcodebuild -create-xcframework \
    -library "${work_dir}/ios/libcmavsdk.a" -headers "${headers_dir}" \
    -library "${work_dir}/ios_simulator/libcmavsdk.a" -headers "${headers_dir}" \
    -library "${work_dir}/macos/libcmavsdk.a" -headers "${headers_dir}" \
    -output "${xcframework}"

rm -rf "${work_dir}"

echo
echo "Created ${xcframework}"
xcrun xcodebuild -version >/dev/null  # keeps xcodebuild's exit status meaningful

# The checksum is what Package.swift pins a remote binaryTarget to.
(cd "${output_dir}" && zip -qry cmavsdk.xcframework.zip cmavsdk.xcframework)
echo "Created ${output_dir}/cmavsdk.xcframework.zip"
echo "checksum: $(swift package compute-checksum "${output_dir}/cmavsdk.xcframework.zip")"
