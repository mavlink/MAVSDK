//
// Example how to play a tune in ANSI music notation (as used by PX4) from a file.
//
// The raw tune string is sent using PLAY_TUNE via the MavlinkDirect plugin.
//
// A PLAY_TUNE message can only carry 229 characters, and a new tune replaces
// the one currently playing. Longer tunes are therefore split into chunks
// which are sent one after the other, each once the previous one has finished.
//

#include <mavsdk/mavsdk.hpp>
#include <mavsdk/plugins/mavlink_direct/mavlink_direct.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace mavsdk;
using std::chrono::microseconds;

// PLAY_TUNE has tune (30 chars) and tune2 (200 chars), read as one null terminated string.
constexpr size_t tune_len = 30;
constexpr size_t tune2_len = 200;
constexpr size_t max_chunk_len = tune_len + tune2_len - 1;

// PX4 only moves on to the next note when its MAVLink receiver loop runs, at least
// every 10 ms, so each note can end up to 10 ms late. PX4 ignores a new tune while
// the previous one is still playing, so we wait that worst case before the next part.
constexpr microseconds slack_per_note{10000};
constexpr microseconds slack_per_chunk{100000};

// Parser state, with the defaults that a receiver resets to for every new tune.
struct State {
    unsigned tempo{120};
    unsigned length{4};
    unsigned octave{4};
    char mode{'N'};
};

// One command of the tune, e.g. "L8", "C+16." or "P4".
struct Token {
    std::string text;
    microseconds duration{0};
    State state_before;
};

struct Chunk {
    std::string text;
    microseconds duration{0};
};

void usage(const std::string& bin_name)
{
    std::cerr << "Usage : " << bin_name << " <connection_url> <tune_file>\n"
              << "Connection URL format should be :\n"
              << " For TCP server: tcpin://<our_ip>:<port>\n"
              << " For TCP client: tcpout://<remote_ip>:<port>\n"
              << " For UDP server: udpin://<our_ip>:<port>\n"
              << " For UDP client: udpout://<remote_ip>:<port>\n"
              << " For Serial : serial://</path/to/serial/dev>:<baudrate>]\n"
              << "For example, to connect to the simulator use URL: udpin://0.0.0.0:14540\n"
              << "The tune file contains a tune in ANSI music notation, e.g. ghostbusters.txt.\n";
}

std::optional<std::string> read_tune_file(const std::string& path)
{
    std::ifstream file(path);
    if (!file) {
        return std::nullopt;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();

    // Whitespace is ignored and commands are case insensitive.
    std::string tune;
    for (const char c : buffer.str()) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            tune += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
    }
    return tune;
}

class Tokenizer {
public:
    explicit Tokenizer(const std::string& tune) : _tune(tune) {}

    std::optional<std::vector<Token>> tokenize()
    {
        std::vector<Token> tokens;

        while (_pos < _tune.size()) {
            const size_t start = _pos;
            Token token;
            token.state_before = _state;

            const char c = _tune[_pos++];
            switch (c) {
                case 'T': {
                    const unsigned tempo = next_number();
                    if (tempo < 32 || tempo > 255) {
                        return error(start, "tempo must be between 32 and 255");
                    }
                    _state.tempo = tempo;
                    break;
                }
                case 'L': {
                    const unsigned length = next_number();
                    if (length < 1) {
                        return error(start, "note length must be at least 1");
                    }
                    _state.length = length;
                    break;
                }
                case 'O':
                    _state.octave = std::min(next_number(), 6u);
                    break;
                case '<':
                    if (_state.octave > 0) {
                        --_state.octave;
                    }
                    break;
                case '>':
                    if (_state.octave < 6) {
                        ++_state.octave;
                    }
                    break;
                case 'M': {
                    if (_pos >= _tune.size()) {
                        return error(start, "missing mode after M");
                    }
                    const char mode = _tune[_pos++];
                    if (mode == 'N' || mode == 'L' || mode == 'S') {
                        _state.mode = mode;
                    } else if (mode == 'F' || mode == 'B') {
                        // Foreground/background (repeat) would apply to each chunk, so drop it.
                        continue;
                    } else {
                        return error(start, "unknown mode");
                    }
                    break;
                }
                case 'V':
                    // Volume is ignored by PX4, drop it.
                    next_number();
                    continue;
                case 'P':
                case 'R':
                    token.duration = rest_duration(next_number(), next_dots());
                    break;
                case 'N': {
                    const unsigned note = next_number();
                    if (note > 84) {
                        return error(start, "note number must be between 0 and 84");
                    }
                    token.duration = (note == 0) ? rest_duration(_state.length, next_dots()) :
                                                   note_duration(_state.length, next_dots());
                    break;
                }
                case 'A':
                case 'B':
                case 'C':
                case 'D':
                case 'E':
                case 'F':
                case 'G': {
                    if (_pos < _tune.size() &&
                        (_tune[_pos] == '+' || _tune[_pos] == '#' || _tune[_pos] == '-')) {
                        ++_pos;
                    }
                    const unsigned length = next_number();
                    token.duration =
                        note_duration(length == 0 ? _state.length : length, next_dots());
                    break;
                }
                default:
                    return error(start, "unknown command");
            }

            token.text = _tune.substr(start, _pos - start);
            tokens.push_back(token);
        }

        return tokens;
    }

private:
    unsigned next_number()
    {
        unsigned number = 0;
        while (_pos < _tune.size() && std::isdigit(static_cast<unsigned char>(_tune[_pos]))) {
            number = number * 10 + static_cast<unsigned>(_tune[_pos++] - '0');
        }
        return number;
    }

    unsigned next_dots()
    {
        unsigned dots = 0;
        while (_pos < _tune.size() && _tune[_pos] == '.') {
            ++_pos;
            ++dots;
        }
        return dots;
    }

    // Durations are calculated the same way as in PX4's tunes library.
    microseconds note_duration(unsigned length, unsigned dots) const
    {
        unsigned period = whole_note_us() / std::max(length, 1u);
        unsigned silence = 0;
        if (_state.mode == 'N') {
            silence = period / 8;
        } else if (_state.mode == 'S') {
            silence = period / 4;
        }
        return microseconds{with_dots(period - silence, dots) + silence};
    }

    microseconds rest_duration(unsigned length, unsigned dots) const
    {
        return microseconds{with_dots(whole_note_us() / std::max(length, 1u), dots)};
    }

    unsigned whole_note_us() const { return 60u * 1000u * 1000u * 4u / _state.tempo; }

    static unsigned with_dots(unsigned period, unsigned dots)
    {
        unsigned extension = period / 2;
        while (dots--) {
            period += extension;
            extension /= 2;
        }
        return period;
    }

    std::nullopt_t error(size_t pos, const std::string& reason) const
    {
        std::cerr << "Invalid tune at position " << pos << " (" << _tune.substr(pos, 10)
                  << "...): " << reason << '\n';
        return std::nullopt;
    }

    const std::string& _tune;
    size_t _pos{0};
    State _state;
};

std::string state_prefix(const State& state)
{
    return "T" + std::to_string(state.tempo) + "O" + std::to_string(state.octave) + "L" +
           std::to_string(state.length) + "M" + state.mode;
}

std::vector<Chunk> split_into_chunks(const std::vector<Token>& tokens)
{
    std::vector<Chunk> chunks;

    for (const auto& token : tokens) {
        if (chunks.empty()) {
            chunks.push_back(Chunk{});
        } else if (chunks.back().text.size() + token.text.size() > max_chunk_len) {
            // Every chunk is played as a new tune, so restore the state it starts with.
            chunks.push_back(Chunk{state_prefix(token.state_before), microseconds{0}});
        }
        chunks.back().text += token.text;
        if (token.duration > microseconds{0}) {
            chunks.back().duration += token.duration + slack_per_note;
        }
    }

    return chunks;
}

int main(int argc, char** argv)
{
    if (argc != 3) {
        usage(argv[0]);
        return 1;
    }

    const auto tune = read_tune_file(argv[2]);
    if (!tune) {
        std::cerr << "Could not read tune file: " << argv[2] << '\n';
        return 1;
    }

    Tokenizer tokenizer{tune.value()};
    const auto tokens = tokenizer.tokenize();
    if (!tokens) {
        return 1;
    }

    const auto chunks = split_into_chunks(tokens.value());
    if (chunks.empty()) {
        std::cerr << "Tune file is empty\n";
        return 1;
    }

    auto config = Mavsdk::Configuration{ComponentType::GroundStation};
    Mavsdk mavsdk{config};
    ConnectionResult connection_result = mavsdk.add_any_connection(argv[1]);

    if (connection_result != ConnectionResult::Success) {
        std::cerr << "Connection failed: " << connection_result << '\n';
        return 1;
    }

    auto system = mavsdk.first_autopilot(3.0);
    if (!system) {
        std::cerr << "Timed out waiting for system\n";
        return 1;
    }

    MavlinkDirect mavlink_direct{system.value()};

    auto next_send_time = std::chrono::steady_clock::now();

    for (size_t i = 0; i < chunks.size(); ++i) {
        const auto& chunk = chunks[i];

        // The tune only contains characters which need no escaping in JSON.
        const std::string tune1 = chunk.text.substr(0, tune_len);
        const std::string tune2 = chunk.text.size() > tune_len ? chunk.text.substr(tune_len) : "";

        MavlinkDirect::MavlinkMessage message{};
        message.message_name = "PLAY_TUNE";
        message.system_id = config.get_system_id();
        message.component_id = config.get_component_id();
        message.target_system_id = system.value()->get_system_id();
        message.target_component_id = 1; // MAV_COMP_ID_AUTOPILOT1
        message.fields_json = R"({"tune": ")" + tune1 + R"(", "tune2": ")" + tune2 + R"("})";

        std::this_thread::sleep_until(next_send_time);

        const auto result = mavlink_direct.send_message(message);
        if (result != MavlinkDirect::Result::Success) {
            std::cerr << "Sending PLAY_TUNE failed: " << result << '\n';
            return 1;
        }

        std::cout << "Playing part " << (i + 1) << "/" << chunks.size() << " ("
                  << std::chrono::duration_cast<std::chrono::milliseconds>(chunk.duration).count()
                  << " ms): " << chunk.text << '\n';

        next_send_time += chunk.duration + slack_per_chunk;
    }

    // Wait for the last part to finish.
    std::this_thread::sleep_until(next_send_time);

    return 0;
}
