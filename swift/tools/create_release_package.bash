#!/usr/bin/env bash

# Creates what gets published to https://github.com/mavlink/MAVSDK-Swift for a
# release: the Swift sources, with a manifest that downloads the XCFramework from
# the release of this repository.
#
# Usage:
#   create_release_package.bash <tag> <xcframework.zip> <output-dir>
#
# The XCFramework has to be the file that is uploaded to the release, because
# the manifest contains its checksum.

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
swift_root="$(cd "${script_dir}/.." && pwd)"

usage="usage: create_release_package.bash <tag> <xcframework.zip> <output-dir>"
tag="${1:?${usage}}"
xcframework_zip="${2:?${usage}}"
output_dir="${3:?${usage}}"

if [ -e "${output_dir}" ]; then
    echo "${output_dir} already exists! Aborting..."
    exit 1
fi

checksum="$(swift package compute-checksum "${xcframework_zip}")"
url="https://github.com/mavlink/MAVSDK/releases/download/${tag}/cmavsdk.xcframework.zip"

mkdir -p "${output_dir}/Sources"
cp -R "${swift_root}/Sources/Mavsdk" "${output_dir}/Sources/Mavsdk"
cp "${swift_root}/../LICENSE.md" "${output_dir}/LICENSE.md"

cat > "${output_dir}/README.md" << EOF
# MAVSDK-Swift

The Swift package of [MAVSDK](https://github.com/mavlink/MAVSDK) ${tag}, for iOS
and macOS.

\`\`\`swift
.package(url: "https://github.com/mavlink/MAVSDK-Swift", from: "${tag#v}")
\`\`\`

This repository only contains the releases. The sources, the documentation and
the issues are in [MAVSDK](https://github.com/mavlink/MAVSDK/tree/main/swift).

If you come from version 1, which used gRPC and RxSwift, see the
[migration guide](https://mavsdk.mavlink.io/main/en/swift/migration.html).
EOF

# The manifest is the one for development with a downloaded binary target, and
# without the tests and the options for local builds.
python3 - "${swift_root}/Package.swift" "${output_dir}/Package.swift" "${url}" "${checksum}" << 'EOF'
import re
import sys

source, destination, url, checksum = sys.argv[1:]
manifest = open(source).read()

package = manifest[manifest.index("let package = Package(") :]
package, replaced = re.subn(
    r"^        cmavsdk,$",
    f"""        .binaryTarget(
            name: "CMavsdk",
            url: "{url}",
            checksum: "{checksum}"
        ),""",
    package,
    flags=re.MULTILINE,
)
package, settings = re.subn(r"\] \+ linkerSettings$", "]", package, flags=re.MULTILINE)
package, tests = re.subn(r"^        \.testTarget\(.*?^        \),\n", "", package, flags=re.MULTILINE | re.DOTALL)
if (replaced, settings, tests) != (1, 1, 1):
    sys.exit("Package.swift does not look as expected, adapt create_release_package.bash")

with open(destination, "w") as file:
    file.write(f"// swift-tools-version: 6.0\n\nimport PackageDescription\n\n{package}")
EOF

echo "Created ${output_dir} for ${tag}"
