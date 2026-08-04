#!/bin/bash

set -e  # Exit on any error

usage() {
    cat << EOF
    Usage: ./generate_from_protos.bash [options]

    -h, --help                   Show help
    -b, --build-dir BUILD_DIR    C++ build directory (passed to C++ generation script)
EOF
}

# Get the directory where this script is located
script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
project_root="$(cd "$script_dir/.." && pwd)"
proto_dir="$project_root/proto/protos"
pb_plugins_dir="$project_root/proto/pb_plugins"

build_dir_args=()
options=$(getopt -l "help,build-dir:" -o "hb:" -a -- "$@")

eval set -- "$options"

while true
do
    case $1 in
        -h|--help)
            usage
            exit 0
            ;;
        -b|--build-dir)
            shift
            build_dir_args=("--build-dir" "$(cd "$1" && pwd)")
            ;;
        --)
            shift
            break;;
    esac
shift
done

# Function to setup and activate virtual environment
setup_venv() {
    if [ -z "$VIRTUAL_ENV" ]; then
        echo "Not in a virtual environment. Setting up..."

        if [ ! -d "$project_root/venv" ]; then
            echo "Creating virtual environment..."
            python3 -m venv "$project_root/venv"
        fi

        echo "Activating virtual environment..."
        source "$project_root/venv/bin/activate"


        echo "Virtual environment setup complete."
    else
        echo "Already in a virtual environment: $VIRTUAL_ENV"
    fi

    # Always install the generator from the proto submodule so that the
    # templates and the generator can't drift apart.
    echo "Installing protoc-gen-mavsdk from the proto submodule..."
    pip install --quiet "$pb_plugins_dir"
}

# Main execution
main() {
    echo "Setting up venv..."
    setup_venv

    echo "Starting protoc code generation..."

    echo "------------------"
    echo "Generating C++"
    echo "------------------"
    pushd cpp
    ./tools/generate_from_protos.sh "${build_dir_args[@]}"
    popd

    echo "------------------"
    echo "Generating C"
    echo "------------------"
    pushd c
    ./tools/generate_from_protos.bash
    popd

    echo "------------------"
    echo "Generating Python (sync and asyncio)"
    echo "------------------"
    pushd py/mavsdk
    ./tools/generate_from_protos.bash
    popd

    echo "------------------"
    echo "Generating JNI"
    echo "------------------"
    pushd jni
    ./tools/generate_from_protos.bash
    popd

    echo "------------------"
    echo "Generating Kotlin"
    echo "------------------"
    pushd kt/mavsdk-kotlin
    ./tools/generate_from_protos.bash
    popd

    echo "------------------"
    echo "Generating Swift"
    echo "------------------"
    # The generated sources still have to go through swift-format, which ships
    # with the Swift toolchain, so there is nothing to be gained by generating
    # them where it is unavailable.
    if command -v swift > /dev/null; then
        ./swift/tools/generate_from_protos.bash
    else
        echo "No swift toolchain found, skipping (see swift/README.md)."
    fi

    echo "All languages were generated successfully!"
}

# Run main function
main
