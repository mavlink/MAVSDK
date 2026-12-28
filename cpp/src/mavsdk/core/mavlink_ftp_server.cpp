#include <algorithm>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <filesystem>
#include <future>

#include "mavlink_ftp_server.hpp"
#include "mavlink_target.hpp"
#include "server_component_impl.hpp"
#include "unused.hpp"
#include "crc32.hpp"
#include "fs_utils.hpp"

namespace mavsdk {

namespace fs = std::filesystem;

MavlinkFtpServer::MavlinkFtpServer(ServerComponentImpl& server_component_impl) :
    _server_component_impl(server_component_impl),
    _burst_timer(server_component_impl.io_context())
{
    if (const char* env_p = std::getenv("MAVSDK_FTP_DEBUGGING")) {
        if (std::string(env_p) == "1") {
            LogDebug("Ftp debugging is on.");
            _debugging = true;
        }
    }

    _server_component_impl.register_mavlink_message_handler(
        MAVLINK_MSG_ID_FILE_TRANSFER_PROTOCOL,
        [this](const mavlink_message_t& message) { process_mavlink_ftp_message(message); },
        this);
}

void MavlinkFtpServer::process_mavlink_ftp_message(const mavlink_message_t& msg)
{
    // TODO: implement stream sending
    bool stream_send = false;
    UNUSED(stream_send);

    mavlink_file_transfer_protocol_t ftp_req;
    mavlink_msg_file_transfer_protocol_decode(&msg, &ftp_req);

    if (_debugging) {
        LogDebug(
            "Processing FTP message to target compid: {}, our compid: {}",
            ftp_req.target_component,
            _server_component_impl.get_own_component_id());
    }

    const uint32_t ftp_target_system_id = target_system_id(msg);
    if (ftp_target_system_id != 0 &&
        ftp_target_system_id != _server_component_impl.get_own_system_id()) {
        if (_debugging) {
            LogDebug("Received FTP message with wrong target system ID");
        }
        return;
    }

    if (ftp_req.target_component != 0 &&
        ftp_req.target_component != _server_component_impl.get_own_component_id()) {
        if (_debugging) {
            LogDebug("Received FTP message with wrong target component ID");
        }
        return;
    }

    const PayloadHeader& payload = *reinterpret_cast<PayloadHeader*>(&ftp_req.payload[0]);

    // Basic sanity check: validate length before use.
    if (payload.size > max_data_length) {
        auto response = PayloadHeader{};
        response.seq_number = payload.seq_number + 1;
        response.req_opcode = payload.opcode;
        response.opcode = Opcode::RSP_NAK;
        response.data[0] = ServerResult::ERR_INVALID_DATA_SIZE;
        response.size = 1;
        _send_mavlink_ftp_message(response);

    } else {
        if (_debugging) {
            LogDebug(
                "FTP opcode: {}, size: {}, offset: {}, seq: {}",
                (int)payload.opcode,
                (int)payload.size,
                (int)payload.offset,
                payload.seq_number);
        }

        _target_system_id = msg.sysid;
        _target_component_id = msg.compid;

        switch (payload.opcode) {
            case Opcode::CMD_NONE:
                if (_debugging) {
                    LogDebug("OPC:CMD_NONE");
                }
                break;

            case Opcode::CMD_TERMINATE_SESSION:
                if (_debugging) {
                    LogDebug("OPC:CMD_TERMINATE_SESSION");
                }
                _work_terminate(payload);
                break;

            case Opcode::CMD_RESET_SESSIONS:
                if (_debugging) {
                    LogDebug("OPC:CMD_RESET_SESSIONS");
                }
                _work_reset(payload);
                break;

            case Opcode::CMD_LIST_DIRECTORY:
                if (_debugging) {
                    LogDebug("OPC:CMD_LIST_DIRECTORY");
                }
                _work_list(payload, false);
                break;

            case Opcode::CMD_LIST_DIRECTORY_WITH_TIME:
                if (_debugging) {
                    LogDebug("OPC:CMD_LIST_DIRECTORY_WITH_TIME");
                }
                _work_list(payload, true);
                break;

            case Opcode::CMD_OPEN_FILE_RO:
                if (_debugging) {
                    LogDebug("OPC:CMD_OPEN_FILE_RO");
                }
                _work_open_file_readonly(payload);
                break;

            case Opcode::CMD_CREATE_FILE:
                if (_debugging) {
                    LogDebug("OPC:CMD_CREATE_FILE");
                }
                _work_create_file(payload);
                break;

            case Opcode::CMD_OPEN_FILE_WO:
                if (_debugging) {
                    LogDebug("OPC:CMD_OPEN_FILE_WO");
                }
                _work_open_file_writeonly(payload);
                break;

            case Opcode::CMD_READ_FILE:
                if (_debugging) {
                    LogDebug("OPC:CMD_READ_FILE");
                }
                _work_read(payload);
                break;

            case Opcode::CMD_BURST_READ_FILE:
                if (_debugging) {
                    LogDebug("OPC:CMD_BURST_READ_FILE");
                }
                _work_burst(payload);
                break;

            case Opcode::CMD_WRITE_FILE:
                if (_debugging) {
                    LogDebug("OPC:CMD_WRITE_FILE");
                }
                _work_write(payload);
                break;

            case Opcode::CMD_REMOVE_FILE:
                if (_debugging) {
                    LogDebug("OPC:CMD_REMOVE_FILE");
                }
                _work_remove_file(payload);
                break;

            case Opcode::CMD_RENAME:
                if (_debugging) {
                    LogDebug("OPC:CMD_RENAME");
                }
                _work_rename(payload);
                break;

            case Opcode::CMD_CREATE_DIRECTORY:
                if (_debugging) {
                    LogDebug("OPC:CMD_CREATE_DIRECTORY");
                }
                _work_create_directory(payload);
                break;

            case Opcode::CMD_REMOVE_DIRECTORY:
                if (_debugging) {
                    LogDebug("OPC:CMD_REMOVE_DIRECTORY");
                }
                _work_remove_directory(payload);
                break;

            case Opcode::CMD_CALC_FILE_CRC32:
                if (_debugging) {
                    LogDebug("OPC:CMD_CALC_FILE_CRC32");
                }
                _work_calc_file_CRC32(payload);
                break;

            default:
                // Not for us, ignore it.
                return;
        }
    }
}

MavlinkFtpServer::~MavlinkFtpServer()
{
    // Blocking, so that no message can be dispatched into us while we are destroyed.
    _server_component_impl.unregister_all_mavlink_message_handlers_blocking(this);

    std::lock_guard<std::mutex> lock(_mutex);
    _reset();
}

void MavlinkFtpServer::_send_mavlink_ftp_message(const PayloadHeader& payload)
{
    if (uint8_t(payload.opcode) == 0) {
        abort();
    }

    _server_component_impl.queue_message([&](MavlinkAddress mavlink_address, uint8_t channel) {
        mavlink_message_t message;
        mavlink_msg_file_transfer_protocol_pack_chan(
            mavlink_address.system_id,
            mavlink_address.component_id,
            channel,
            &message,
            _network_id,
            _target_system_id,
            _target_component_id,
            reinterpret_cast<const uint8_t*>(&payload));
        return message;
    });
}

std::string MavlinkFtpServer::_data_as_string(const PayloadHeader& payload, size_t entry)
{
    // Only ever scan within the bytes the sender claims are valid. payload.size is
    // validated to be <= max_data_length before we get here, but clamp defensively so
    // we can never read past the fixed data[] buffer regardless of the input.
    const size_t data_length = std::min(static_cast<size_t>(payload.size), size_t{max_data_length});

    size_t start = 0;
    size_t end = 0;

    for (int i = entry; i >= 0; --i) {
        start = end;
        if (start >= data_length) {
            // The requested entry is beyond the available data.
            return {};
        }
        end +=
            strnlen(reinterpret_cast<const char*>(&payload.data[start]), data_length - start) + 1;
    }

    // The trailing field may not be null-terminated within the valid data, in which case
    // strnlen pushed end one past data_length. Clamp it back so the memcpy stays in bounds.
    end = std::min(end, data_length);
    if (end <= start) {
        return {};
    }

    std::string result;
    result.resize(end - start);
    std::memcpy(result.data(), &payload.data[start], end - start);

    // Drop the null terminator, otherwise e.g. "..\0" passes the root dir check.
    if (!result.empty() && result.back() == '\0') {
        result.pop_back();
    }

    return result;
}

std::variant<std::string, MavlinkFtpServer::ServerResult>
MavlinkFtpServer::_path_from_payload(const PayloadHeader& payload, size_t entry)
{
    // Requires lock

    auto data = _data_as_string(payload, entry);
    return _path_from_string(data);
}

std::variant<std::string, MavlinkFtpServer::ServerResult>
MavlinkFtpServer::_path_from_string(const std::string& payload_path)
{
    // Requires lock

    // No permission whatsoever if the root dir is not set.
    if (_root_dir.empty()) {
        LogWarn("Root dir not set!");
        return ServerResult::ERR_FAIL;
    }

    // Take a copy before we mess with it.
    auto temp_path = payload_path;

    // We strip leading slashes (like absolute paths).
    if (temp_path.size() >= 1 && temp_path[0] == '/') {
        temp_path = temp_path.substr(1, temp_path.size());
    }

    fs::path combined_path = (utf8_path(_root_dir) / utf8_path(temp_path)).lexically_normal();

    // Check whether the combined path is actually inside the root dir.
    //
    // A plain string-prefix comparison is not enough: for a root dir of "/root",
    // a path like "/root_evil" would share the prefix "/root" but sit outside the
    // root dir. We therefore use lexically_relative and reject any result that
    // climbs out with "..". lexically_relative works purely lexically, which is
    // what we want here as combined_path is already normalized.
    const auto relative = combined_path.lexically_relative(utf8_path(_root_dir));
    if (relative.empty() || *relative.begin() == "..") {
        LogWarn("Not inside root dir: {}, root dir: {}", utf8_string(combined_path), _root_dir);
        return ServerResult::ERR_FAIL;
    }

    return utf8_string(combined_path);
}

void MavlinkFtpServer::set_root_directory(const std::string& root_dir)
{
    std::lock_guard<std::mutex> lock(_mutex);

    std::error_code ec;
    _root_dir = utf8_string(fs::canonical(utf8_path(root_dir), ec));
    if (ec) {
        LogWarn("Root dir could not be made absolute: {}", ec.message());
    }
    if (_debugging) {
        LogDebug("Set root dir to: {} from: {}", _root_dir, root_dir);
    }
}

void MavlinkFtpServer::_work_list(const PayloadHeader& payload, bool with_time)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);

    auto maybe_path = _path_from_payload(payload);
    if (std::holds_alternative<ServerResult>(maybe_path)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = std::get<ServerResult>(maybe_path);
        _send_mavlink_ftp_message(response);
        return;
    }

    fs::path path = utf8_path(std::get<std::string>(maybe_path));

    uint8_t offset = 0;

    // Move to the requested offset
    uint32_t requested_offset = payload.offset;

    std::error_code ec;
    if (!fs::exists(path, ec)) {
        LogWarn("FTP: can't open path {}", utf8_string(path));
        // this is not an FTP error, abort directory by simulating eof
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (!fs::is_directory(path, ec)) {
        LogWarn("FTP: can't list, not a directory: {}", utf8_string(path));
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (_debugging) {
        LogDebug("Opening path: {}", utf8_string(path));
    }

    // Use the error_code overloads, an exception would terminate the process.
    std::error_code iter_ec;
    const auto canonical_path = fs::canonical(path, iter_ec);
    auto it = iter_ec ? fs::directory_iterator() : fs::directory_iterator(canonical_path, iter_ec);
    if (iter_ec) {
        LogWarn("FTP: can't open directory {}: {}", utf8_string(path), iter_ec.message());
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    for (; !iter_ec && it != fs::directory_iterator(); it.increment(iter_ec)) {
        const auto& entry = *it;
        if (requested_offset > 0) {
            requested_offset--;
            continue;
        }
        const auto name = entry.path().filename();
        const auto name_utf8 = utf8_string(name);

        std::string payload_str;

        const auto is_regular_file = entry.is_regular_file(ec);
        if (ec) {
            LogWarn(
                "Could not determine whether '{}' is a file: {}",
                utf8_string(entry.path()),
                ec.message());
            continue;
        }

        const auto is_directory = entry.is_directory(ec);
        if (ec) {
            LogWarn(
                "Could not determine whether '{}' is a directory: {}",
                utf8_string(entry.path()),
                ec.message());
            continue;
        }

        // For CMD_LIST_DIRECTORY_WITH_TIME, each entry additionally carries its
        // last-modification time in seconds since the UNIX epoch (UTC), or 0 if unknown.
        uint64_t modification_time_s = 0;
        if (with_time) {
            const auto ftime = fs::last_write_time(entry.path(), ec);
            if (ec) {
                // Modification time is not known, leave it at 0.
                ec.clear();
            } else {
                // Convert the file_clock time_point to a system_clock (UTC, UNIX epoch) one.
                // file_clock::to_sys and std::chrono::clock_cast are not portable across all
                // standard libraries (e.g. MSVC's file_clock has no to_sys), so use the
                // now()-offset approach which works everywhere.
                const auto sys_time =
                    std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                        ftime - decltype(ftime)::clock::now() + std::chrono::system_clock::now());
                const auto secs =
                    std::chrono::duration_cast<std::chrono::seconds>(sys_time.time_since_epoch())
                        .count();
                if (secs > 0) {
                    modification_time_s = static_cast<uint64_t>(secs);
                }
            }
        }

        if (is_regular_file) {
            const auto filesize = fs::file_size(entry.path(), ec);
            if (ec) {
                LogWarn(
                    "Could not get file size of '{}': {}", utf8_string(entry.path()), ec.message());
                continue;
            }

            if (_debugging) {
                LogDebug("Found file: {}, size: {} bytes", name_utf8, filesize);
            }

            payload_str += 'F';
            payload_str += name_utf8;
            payload_str += '\t';
            payload_str += std::to_string(filesize);
            if (with_time) {
                payload_str += '\t';
                payload_str += std::to_string(modification_time_s);
            }

        } else if (is_directory) {
            if (_debugging) {
                LogDebug("Found directory: {}", name_utf8);
            }

            payload_str += 'D';
            payload_str += name_utf8;
            if (with_time) {
                // Directories have no meaningful size; report 0.
                payload_str += '\t';
                payload_str += '0';
                payload_str += '\t';
                payload_str += std::to_string(modification_time_s);
            }

        } else {
            // Ignore all other types.
            continue;
        }

        auto required_len = payload_str.length() + 1;

        // Do we have room for the dir entry and the null terminator?
        if (offset + required_len > max_data_length) {
            if (offset == 0) {
                // The entry doesn't even fit into an empty payload, e.g. because the
                // name is very long. We can't ever send it, so we send a skip entry
                // instead. Otherwise the listing would stall here and all entries
                // after this one would be lost.
                LogWarn("Skipping entry '{}', name too long for one payload", name_utf8);
                response.data[offset++] = 'S';
                response.data[offset++] = '\0';
                continue;
            }
            break;
        }

        std::memcpy(&response.data[offset], payload_str.c_str(), required_len);

        offset += static_cast<uint8_t>(required_len);
    }

    if (offset == 0) {
        // We are done and need to respond with EOF.
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_EOF;

    } else {
        response.opcode = Opcode::RSP_ACK;
        response.size = offset;
    }

    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_open_file_readonly(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);
    if (_session_info.ifstream.is_open()) {
        _reset();
    }

    std::string path;
    {
        auto maybe_path = _path_from_payload(payload);
        if (std::holds_alternative<ServerResult>(maybe_path)) {
            response.opcode = Opcode::RSP_NAK;
            response.size = 1;
            response.data[0] = std::get<ServerResult>(maybe_path);
            _send_mavlink_ftp_message(response);
            return;
        }

        path = std::get<std::string>(maybe_path);
    }

    if (_debugging) {
        LogInfo("Finding {} in {}", path, _root_dir);
    }
    if (path.rfind(_root_dir, 0) != 0) {
        LogWarn("FTP: invalid path {}", path);
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (_debugging) {
        LogDebug("Going to open readonly: {}", path);
    }

    std::error_code ec;
    if (!fs::exists(utf8_path(path), ec)) {
        LogErr("FTP: Open failed - file doesn't exist");
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }

    auto file_size = static_cast<uint32_t>(fs::file_size(utf8_path(path), ec));
    if (ec) {
        LogErr("Could not determine file size of '{}': {}", path, ec.message());
        return;
    }

    if (_debugging) {
        LogDebug("Determined filesize to be: {} bytes", file_size);
    }

    std::ifstream ifstream;
    ifstream.open(utf8_path(path), std::ios::in | std::ios::binary);

    if (!ifstream.is_open()) {
        LogWarn("FTP: Open failed");
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    _session_info.ifstream = std::move(ifstream);
    _session_info.file_size = file_size;

    response.opcode = Opcode::RSP_ACK;
    response.session = 0;
    response.seq_number = payload.seq_number + 1;
    response.size = sizeof(uint32_t);
    std::memcpy(response.data, &file_size, response.size);

    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_open_file_writeonly(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);

    if (_session_info.ofstream.is_open()) {
        _reset();
    }

    std::string path;
    {
        auto maybe_path = _path_from_payload(payload);
        if (std::holds_alternative<ServerResult>(maybe_path)) {
            response.opcode = Opcode::RSP_NAK;
            response.size = 1;
            response.data[0] = std::get<ServerResult>(maybe_path);
            _send_mavlink_ftp_message(response);
            return;
        }

        path = std::get<std::string>(maybe_path);
    }

    if (path.empty()) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (_debugging) {
        LogDebug("Finding {} in {}", path, _root_dir);
    }
    if (path.rfind(_root_dir, 0) != 0) {
        LogWarn("FTP: invalid path {}", path);
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (_debugging) {
        LogDebug("Going to open writeonly: {}", path);
    }

    // fail only if requested open for read
    std::error_code ec;
    if (!fs::exists(utf8_path(path), ec)) {
        LogWarn("FTP: Open failed - file not found");
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }

    auto file_size = static_cast<uint32_t>(fs::file_size(utf8_path(path), ec));
    if (ec) {
        LogErr("Could not determine file size of '{}': {}", path, ec.message());
        return;
    }

    if (_debugging) {
        LogDebug("Determined filesize to be: {} bytes", file_size);
    }

    std::ofstream ofstream;
    ofstream.open(utf8_path(path), std::ios::out | std::ios::binary);

    if (!ofstream.is_open()) {
        LogWarn("FTP: Open failed");
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    _session_info.ofstream = std::move(ofstream);
    _session_info.file_size = file_size;

    response.opcode = Opcode::RSP_ACK;
    response.session = 0;
    response.size = sizeof(uint32_t);
    std::memcpy(response.data, &file_size, response.size);

    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_create_file(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);
    if (_session_info.ofstream.is_open()) {
        _reset();
    }

    std::string path;
    {
        auto maybe_path = _path_from_payload(payload);
        if (std::holds_alternative<ServerResult>(maybe_path)) {
            response.opcode = Opcode::RSP_NAK;
            response.size = 1;
            response.data[0] = std::get<ServerResult>(maybe_path);
            _send_mavlink_ftp_message(response);
            return;
        }

        path = std::get<std::string>(maybe_path);
    }

    if (path.empty()) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (_debugging) {
        LogInfo("Finding {} in {}", path, _root_dir);
    }
    if (path.rfind(_root_dir, 0) != 0) {
        LogWarn("FTP: invalid path {}", path);
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (_debugging) {
        LogDebug("Creating file: {}", path);
    }

    std::ofstream ofstream;
    ofstream.open(utf8_path(path), std::ios::out | std::ios::binary);

    if (!ofstream.is_open()) {
        LogWarn("FTP: Open failed");
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    _session_info.ofstream = std::move(ofstream);
    _session_info.file_size = 0;

    response.session = 0;
    response.size = 0;
    response.opcode = Opcode::RSP_ACK;

    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_read(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);
    if (payload.session != 0 || !_session_info.ifstream.is_open()) {
        _reset();
    }

    // We have to test seek past EOF ourselves, lseek will allow seek past EOF
    if (payload.offset >= _session_info.file_size) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_EOF;
        if (_debugging) {
            LogDebug("Reached EOF reading");
        }
        _send_mavlink_ftp_message(response);
        return;
    }

    _session_info.ifstream.clear();
    _session_info.ifstream.seekg(payload.offset);
    if (_session_info.ifstream.fail()) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        LogWarn("Seek failed");
        _send_mavlink_ftp_message(response);
        return;
    }

    if (_debugging) {
        LogWarn("Read at {} for {}", payload.offset, int(payload.size));
    }

    const uint32_t remaining = _session_info.file_size - payload.offset;
    const uint32_t bytes_to_read = std::min<uint32_t>(payload.size, remaining);

    _session_info.ifstream.read(reinterpret_cast<char*>(response.data), bytes_to_read);

    if (_session_info.ifstream.fail() && !_session_info.ifstream.eof()) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        LogWarn("Read failed");
        _send_mavlink_ftp_message(response);
        return;
    }

    const auto bytes_read = static_cast<uint32_t>(_session_info.ifstream.gcount());

    if (bytes_read == 0 && bytes_to_read > 0) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_EOF;
        if (_debugging) {
            LogDebug("Reached EOF reading");
        }
        _send_mavlink_ftp_message(response);
        return;
    }

    response.offset = payload.offset;
    response.size = static_cast<uint8_t>(bytes_read);
    response.opcode = Opcode::RSP_ACK;

    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_burst(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);
    if (payload.session != 0 || !_session_info.ifstream.is_open()) {
        _reset();
    }

    // The size is the number of bytes per burst packet. With 0 every packet is empty and
    // the offset never moves, so the burst would never end.
    if (payload.size == 0) {
        response.seq_number = payload.seq_number + 1;
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_INVALID_DATA_SIZE;
        _send_mavlink_ftp_message(response);
        return;
    }

    // We have to test seek past EOF ourselves, lseek will allow seek past EOF
    if (payload.offset >= _session_info.file_size) {
        response.seq_number = payload.seq_number + 1;
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_EOF;
        if (_debugging) {
            LogDebug("Reached EOF reading");
        }
        _send_mavlink_ftp_message(response);
        return;
    }

    if (_debugging) {
        LogDebug("Seek to {}", payload.offset);
    }
    _session_info.ifstream.clear();
    _session_info.ifstream.seekg(payload.offset);
    if (_session_info.ifstream.fail()) {
        response.seq_number = payload.seq_number + 1;
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        LogErr("Seek failed");
        _send_mavlink_ftp_message(response);
        return;
    }

    _session_info.burst_offset = payload.offset;
    _session_info.burst_part_end =
        (payload.offset >
         _session_info.file_size - std::min(kBurstPartSize, _session_info.file_size)) ?
            _session_info.file_size :
            std::min(payload.offset + kBurstPartSize, _session_info.file_size);
    _session_info.burst_chunk_size = payload.size;
    _burst_seq = payload.seq_number + 1;

    // Cancel a burst that may still be running for the previous request.
    _burst_timer.cancel();
    _session_info.burst_active = true;

    // Schedule sending out burst messages.
    _schedule_burst_packet(kBurstPacketInterval);

    // Don't send response as that's done from the burst timer above.
}

void MavlinkFtpServer::_schedule_burst_packet(std::chrono::milliseconds delay)
{
    _burst_timer.expires_after(delay);
    _burst_timer.async_wait([this](const asio::error_code& ec) {
        if (ec) {
            // Cancelled, e.g. by a new burst request or by _reset().
            return;
        }

        std::unique_lock<std::mutex> lock(_mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            // Someone is working on the session right now. Come back in a moment rather
            // than blocking the io thread waiting for them.
            _schedule_burst_packet(std::chrono::milliseconds(1));
            return;
        }

        if (!_session_info.burst_active) {
            return;
        }

        if (_send_burst_packet()) {
            _session_info.burst_active = false;
            return;
        }

        _schedule_burst_packet(kBurstPacketInterval);
    });
}

// Requires _mutex to be held. Returns true if sending is complete.
bool MavlinkFtpServer::_send_burst_packet()
{
    if (!_session_info.ifstream.is_open()) {
        return false;
    }

    PayloadHeader burst_packet{};
    burst_packet.req_opcode = Opcode::CMD_BURST_READ_FILE;
    burst_packet.seq_number = _burst_seq++;

    _make_burst_packet(burst_packet);

    _send_mavlink_ftp_message(burst_packet);

    if (burst_packet.burst_complete == 1) {
        return true;
    }

    if (burst_packet.opcode == Opcode::RSP_NAK) {
        // The read failed, and it will keep failing: stop the burst rather than
        // sending the same NAK every couple of milliseconds until the client
        // resets the session.
        return true;
    }

    return false;
}

void MavlinkFtpServer::_make_burst_packet(PayloadHeader& packet)
{
    uint32_t bytes_to_read = std::min(
        static_cast<uint32_t>(_session_info.burst_chunk_size),
        _session_info.file_size - _session_info.burst_offset);

    if (_debugging) {
        LogDebug("Burst read of {} bytes at {}", bytes_to_read, _session_info.burst_offset);
    }

    // A burst and the plain reads that fill its gaps share one stream, so we cannot carry
    // the position from packet to packet: a read in between leaves it somewhere else and
    // the burst would happily send those bytes under its own offset. Seek every time, and
    // clear first so that an earlier failure does not stick to the session.
    _session_info.ifstream.clear();
    _session_info.ifstream.seekg(_session_info.burst_offset);
    if (_session_info.ifstream.fail()) {
        packet.opcode = Opcode::RSP_NAK;
        packet.size = 1;
        packet.data[0] = ServerResult::ERR_FAIL;
        LogWarn("Burst seek failed");
        return;
    }

    _session_info.ifstream.read(reinterpret_cast<char*>(packet.data), bytes_to_read);

    if (_session_info.ifstream.fail()) {
        packet.opcode = Opcode::RSP_NAK;
        packet.size = 1;
        packet.data[0] = ServerResult::ERR_FAIL;
        LogWarn("Burst read failed");
        return;
    }

    const uint32_t bytes_read = _session_info.ifstream.gcount();
    packet.size = bytes_read;
    packet.opcode = Opcode::RSP_ACK;

    packet.offset = _session_info.burst_offset;
    _session_info.burst_offset += bytes_read;

    if (_session_info.burst_offset >= _session_info.burst_part_end ||
        _session_info.burst_offset == _session_info.file_size) {
        // Either the file or this part of it is done, so this burst ends here. If there
        // is more file left, the client asks for the next part.
        packet.burst_complete = 1;
        if (_debugging) {
            LogDebug("Burst part complete at {}", _session_info.burst_offset);
        }
    }
}

void MavlinkFtpServer::_work_write(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);
    if (payload.session != 0 && !_session_info.ofstream.is_open()) {
        _reset();
    }

    _session_info.ofstream.seekp(payload.offset);
    if (_session_info.ofstream.fail()) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        LogWarn("Seek failed");
        _send_mavlink_ftp_message(response);
        return;
    }

    _session_info.ofstream.write(reinterpret_cast<const char*>(payload.data), payload.size);
    if (_session_info.ofstream.fail()) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        LogWarn("Write failed");
        _send_mavlink_ftp_message(response);
        return;
    }

    response.opcode = Opcode::RSP_ACK;
    response.size = 0;

    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_terminate(const PayloadHeader& payload)
{
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _reset();
    }

    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;
    response.opcode = Opcode::RSP_ACK;
    response.size = 0;
    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_reset()
{
    // requires lock
    if (_session_info.ifstream.is_open()) {
        _session_info.ifstream.close();
    }

    if (_session_info.ofstream.is_open()) {
        _session_info.ofstream.close();
    }

    _session_info.burst_active = false;
    _burst_timer.cancel();
}

void MavlinkFtpServer::_work_reset(const PayloadHeader& payload)
{
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _reset();
    }

    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;
    response.opcode = Opcode::RSP_ACK;
    response.size = 0;
    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_remove_directory(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);

    auto maybe_path = _path_from_payload(payload);
    if (std::holds_alternative<ServerResult>(maybe_path)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = std::get<ServerResult>(maybe_path);
        _send_mavlink_ftp_message(response);
        return;
    }

    fs::path path = utf8_path(std::get<std::string>(maybe_path));

    std::error_code ec;
    if (!fs::exists(path, ec)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }
    if (ec) {
        LogErr("Call fs::exists for {} returned error: {}", utf8_string(path), ec.message());
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (!fs::remove(path, ec)) {
        LogErr("Call fs::remove returned error: {}", ec.message());
        response.opcode = Opcode::RSP_NAK;
        response.size = 2;
        response.data[0] = ServerResult::ERR_FAIL_ERRNO;
        if (ec == std::errc::directory_not_empty) {
            response.data[1] = ENOTEMPTY;
        } else {
            response.data[1] = static_cast<uint8_t>(ec.value());
        }
        _send_mavlink_ftp_message(response);
        return;
    }

    response.opcode = Opcode::RSP_ACK;
    response.size = 0;
    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_create_directory(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);

    auto maybe_path = _path_from_payload(payload);
    if (std::holds_alternative<ServerResult>(maybe_path)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = std::get<ServerResult>(maybe_path);
        _send_mavlink_ftp_message(response);
        return;
    }

    auto path = std::get<std::string>(maybe_path);

    std::error_code ec;
    if (fs::exists(utf8_path(path), ec)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_EXISTS;
        _send_mavlink_ftp_message(response);
        return;
    }

    if (fs::create_directory(utf8_path(path), ec)) {
        response.opcode = Opcode::RSP_ACK;
    } else {
        response.opcode = Opcode::RSP_NAK;
        response.size = 2;
        response.data[0] = ServerResult::ERR_FAIL_ERRNO;
        response.data[1] = static_cast<uint8_t>(ec.value());
    }

    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_remove_file(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);

    auto maybe_path = _path_from_payload(payload);
    if (std::holds_alternative<ServerResult>(maybe_path)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = std::get<ServerResult>(maybe_path);
        _send_mavlink_ftp_message(response);
        return;
    }

    auto path = std::get<std::string>(maybe_path);

    std::error_code ec;
    if (!fs::exists(utf8_path(path), ec)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }
    if (fs::remove(utf8_path(path), ec)) {
        response.opcode = Opcode::RSP_ACK;
    } else {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
    }

    _send_mavlink_ftp_message(response);
}

void MavlinkFtpServer::_work_rename(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);

    auto maybe_old_name = _path_from_payload(payload, 0);

    if (std::holds_alternative<ServerResult>(maybe_old_name)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = std::get<ServerResult>(maybe_old_name);
        _send_mavlink_ftp_message(response);
        return;
    }

    auto old_name = std::get<std::string>(maybe_old_name);

    auto maybe_new_name = _path_from_payload(payload, 1);

    if (std::holds_alternative<ServerResult>(maybe_new_name)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = std::get<ServerResult>(maybe_new_name);
        _send_mavlink_ftp_message(response);
        return;
    }

    auto new_name = std::get<std::string>(maybe_new_name);

    if (_debugging) {
        LogDebug("Rename from old_name {} to {}", old_name, new_name);
    }

    std::error_code ec;
    if (!fs::exists(utf8_path(old_name), ec)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }

    fs::rename(utf8_path(old_name), utf8_path(new_name), ec);
    if (ec) {
        LogErr(
            "Call fs::rename from {} to {} returned error: {}", old_name, new_name, ec.message());
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL;
        _send_mavlink_ftp_message(response);
        return;
    }

    response.opcode = Opcode::RSP_ACK;
    _send_mavlink_ftp_message(response);
}

MavlinkFtpServer::ServerResult
MavlinkFtpServer::_calc_local_file_crc32(const std::string& path, uint32_t& csum)
{
    std::error_code ec;
    if (!fs::exists(utf8_path(path), ec)) {
        return ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
    }

    std::ifstream ifstream;
    ifstream.open(utf8_path(path), std::ios::in | std::ios::binary);

    if (!ifstream.is_open()) {
        return ServerResult::ERR_FILE_IO_ERROR;
    }

    // Read whole file in buffer size chunks
    Crc32 checksum;
    char buffer[18392];
    do {
        ifstream.read(buffer, sizeof(buffer));

        if (ifstream.fail() && !ifstream.eof()) {
            ifstream.close();
            return ServerResult::ERR_FILE_IO_ERROR;
        }

        auto bytes_read = ifstream.gcount();
        checksum.add((uint8_t*)buffer, bytes_read);

    } while (!ifstream.eof());

    ifstream.close();

    csum = checksum.get();

    return ServerResult::SUCCESS;
}

void MavlinkFtpServer::_work_calc_file_CRC32(const PayloadHeader& payload)
{
    auto response = PayloadHeader{};
    response.seq_number = payload.seq_number + 1;
    response.req_opcode = payload.opcode;

    std::lock_guard<std::mutex> lock(_mutex);

    auto maybe_path = _path_from_payload(payload);
    if (std::holds_alternative<ServerResult>(maybe_path)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = std::get<ServerResult>(maybe_path);
        _send_mavlink_ftp_message(response);
        return;
    }

    auto path = std::get<std::string>(maybe_path);

    std::error_code ec;
    if (!fs::exists(utf8_path(path), ec)) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = ServerResult::ERR_FAIL_FILE_DOES_NOT_EXIST;
        _send_mavlink_ftp_message(response);
        return;
    }

    uint32_t checksum;
    ServerResult res = _calc_local_file_crc32(path, checksum);
    if (res != ServerResult::SUCCESS) {
        response.opcode = Opcode::RSP_NAK;
        response.size = 1;
        response.data[0] = res;
        _send_mavlink_ftp_message(response);
        return;
    }

    response.opcode = Opcode::RSP_ACK;
    response.size = sizeof(uint32_t);
    std::memcpy(response.data, &checksum, response.size);

    _send_mavlink_ftp_message(response);
}

} // namespace mavsdk
