#!/bin/bash

set -e  # Exit on any error

# Get the directory where this script is located
script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
project_root="$(cd "$script_dir/.." && pwd)"
proto_dir="$project_root/../proto/protos"
pb_plugins_dir="$project_root/../proto/pb_plugins"

source "$project_root/../tools/run_parallel.bash"

# macOS has no nproc.
export MAVSDK_GENERATE_JOBS="${MAVSDK_GENERATE_JOBS:-$(getconf _NPROCESSORS_ONLN)}"

# Default plugins if none provided: the ones C++ has, which its own generation
# script lists from the proto directory.
plugins_file="$project_root/../cpp/src/plugins.txt"
default_plugins=()
while IFS= read -r plugin; do
    [ -n "$plugin" ] && default_plugins+=("$plugin")
done < "$plugins_file"

# Use provided plugins or defaults
plugins=("${@:-${default_plugins[@]}}")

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

# Function to run protoc commands for a plugin
process_plugin() {
    local plugin=$1
    local proto_file="$proto_dir/${plugin}/${plugin}.proto"
    local output_dir="$project_root/Sources/Mavsdk/Plugins"
    local template_path="$project_root/templates"

    # Check if proto file exists
    if [ ! -f "$proto_file" ]; then
        echo "Error: Proto file not found: $proto_file"
        return 1
    fi

    # Check if template directory exists
    if [ ! -d "$template_path" ]; then
        echo "Error: Template directory not found: $template_path"
        return 1
    fi

    # Create output directory if it doesn't exist
    mkdir -p "$output_dir"

    echo "Processing $plugin..."

    # Convert snake_case plugin name to UpperCamelCase for the Swift file name
    local swift_name
    swift_name=$(python3 -c "print(''.join(w.capitalize() for w in '${plugin}'.split('_')))")

    echo "  Generating ${swift_name}.swift..."
    protoc "$proto_file" \
        --plugin=protoc-gen-custom="$(which protoc-gen-mavsdk)" \
        -I"$proto_dir/${plugin}" \
        -I"$proto_dir" \
        --custom_out="$output_dir" \
        --custom_opt="output_file=${swift_name}.swift" \
        --custom_opt="template_path=$template_path" \
        --custom_opt="template_file=file.swift.j2" \
        --custom_opt="lstrip_blocks=True" \
        --custom_opt="trim_blocks=True"

    echo "  $plugin processing complete."
}

# Main execution
main() {
    echo "Setting up venv..."
    setup_venv

    echo "Starting protoc code generation..."
    echo "Plugins to process: ${plugins[*]}"

    run_parallel process_plugin "${plugins[@]}"

    echo "All plugins processed successfully!"
    echo
    echo "Now run 'swift format --in-place --recursive swift/Sources/Mavsdk' from the"
    echo "repository root: the templates do not try to get whitespace exactly right."
}

# Run main function
main
